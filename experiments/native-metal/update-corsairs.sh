#!/bin/bash
# Self-contained macOS updater for Corsairs Remaster.
# Runs outside the .app bundle (launched in Terminal.app from the main menu),
# tracks live progress (including Ninja build progress) with clear user guidance,
# blocks accidental manual game launches via .updater-state.json while updating,
# syncs the latest update branch + submodules from GitHub, builds & signs /Applications,
# and automatically relaunches the game on completion.
set -euo pipefail

REPO_URL="https://github.com/veloxico/Corsairs-Remaster.git"
UPDATE_BRANCH="release"  # keep in step with kDefaultCheckUrl in game_updater.cpp
# Only a release commit signed by this key is ever checked out or built. The key travels
# with the installed app, so access to the repository alone cannot deliver an update.
RELEASE_KEY="ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAICHI3Q84VJuhrhjZ9WuCcnZKhirbUq3bIL/BSaejBpTN"
RELEASE_KEY_FINGERPRINT="SHA256:RFiFc7MQg6633QlEQrOxJkf3wUG6VHzRvgyjMNHv5vQ"
# Dependency archive of the original project; its SHA-256 is checked below.
INPUTS_URL="https://github.com/iddictive/Corsairs-Remaster/releases/download/experimental-metal/Corsairs-Metal-build-inputs.tar.gz"
INPUTS_SHA256="da54154935a894e84ca3a9d95248a2586605c5f417ec5965a1b3490cb5439a89"
DEFAULT_APP="/Applications/Corsairs Remaster.app"
BUNDLE_ID="us.iddictive.corsairs"
MIN_FREE_KB=$((12 * 1024 * 1024))

# Generated animations are checked byte for byte. Python 3.12+ sums floats differently,
# so a Homebrew python3 would fail that check: use the system tools first.
export PATH="/usr/bin:/bin:/usr/sbin:/sbin:${PATH:-}"

WAIT_PID=""
APP_PATH="$DEFAULT_APP"
DRY_RUN=0

# verify_release REPO REVISION: succeed only for a valid SSH signature by RELEASE_KEY.
# git accepts any signature format a user has keys for, so other formats are disabled
# and the signing key itself is compared as well.
verify_release() {
    local repo="$1" revision="$2" signers result
    signers=$(mktemp "${TMPDIR:-/tmp}/corsairs-signers.XXXXXX") || return 1
    printf 'corsairs-release namespaces="git" %s\n' "$RELEASE_KEY" > "$signers"
    result=$(GIT_NO_REPLACE_OBJECTS=1 git -C "$repo" \
        -c gpg.program=/usr/bin/false -c gpg.openpgp.program=/usr/bin/false -c gpg.x509.program=/usr/bin/false \
        -c gpg.ssh.program=/usr/bin/ssh-keygen -c gpg.ssh.allowedSignersFile="$signers" \
        -c gpg.ssh.revocationFile= -c log.showSignature=false \
        show -s --format='%G? %GF' "$revision^{commit}" 2>/dev/null) || result=""
    rm -f "$signers"
    [[ "$result" == "G $RELEASE_KEY_FINGERPRINT" ]]
}

# Used by tools/publish_release.sh and its test; touches nothing else.
if [[ "${1:-}" == "--verify-commit" ]]; then
    [[ $# -eq 3 ]] || { echo "Usage: update-corsairs.sh --verify-commit REPO REVISION" >&2; exit 2; }
    verify_release "$2" "$3" && { echo "release signature OK"; exit 0; }
    echo "release signature missing or not trusted" >&2
    exit 1
fi

while [[ $# -gt 0 ]]; do
    case "$1" in
        --wait-pid)
            WAIT_PID="${2:-}"
            shift 2
            ;;
        --app)
            APP_PATH="${2:-}"
            shift 2
            ;;
        --dry-run)
            DRY_RUN=1
            shift
            ;;
        -h|--help)
            echo "Usage: update-corsairs.sh [--wait-pid PID] [--app PATH] [--dry-run]"
            exit 0
            ;;
        *)
            echo "Unknown argument: $1" >&2
            exit 2
            ;;
    esac
done

USER_DIR="$HOME/Library/Application Support/Iddictive Corsairs"
LOG_DIR="$USER_DIR/logs"
LOG_FILE="$LOG_DIR/updater.log"
STATE_FILE="$USER_DIR/.updater-state.json"
mkdir -p "$LOG_DIR"

IS_TTY=0
if [[ -t 1 ]]; then
    IS_TTY=1
fi

set_title() {
    if [[ "$IS_TTY" -eq 1 ]]; then
        printf '\033]0;%s\007' "$1"
    fi
}

write_state() {
    local step_label="$1"
    if [[ "$DRY_RUN" -eq 1 ]]; then
        return
    fi
    local escaped="${step_label//\"/\\\"}"
    local tmp="$STATE_FILE.tmp.$$"
    printf '{"pid": %d, "stage": "%s", "started_at": %d}\n' "$$" "$escaped" "$(date +%s)" > "$tmp"
    mv -f "$tmp" "$STATE_FILE"
    set_title "Корсары — обновление: $step_label"
}

MONITOR_PID=""
cleanup() {
    if [[ -n "$MONITOR_PID" ]]; then
        kill "$MONITOR_PID" 2>/dev/null || true
        wait "$MONITOR_PID" 2>/dev/null || true
        MONITOR_PID=""
    fi
    if [[ "$DRY_RUN" -eq 0 ]]; then
        rm -f "$STATE_FILE" "$STATE_FILE.tmp.$$" 2>/dev/null || true
    fi
}

notify_macos() {
    local title="$1"
    local body="$2"
    if [[ "$DRY_RUN" -eq 0 ]]; then
        /usr/bin/osascript -e "display notification \"${body//\"/\\\"}\" with title \"${title//\"/\\\"}\"" >/dev/null 2>&1 || true
    fi
}

pause_if_interactive() {
    if [[ -t 0 && "$DRY_RUN" -eq 0 ]]; then
        printf '\nНажмите Enter, чтобы закрыть это окно...'
        read -r _ || true
    fi
}

on_error() {
    local code=$?
    local line=${1:-?}
    cleanup
    set_title "Корсары — ошибка обновления"
    echo ""
    echo "================================================================"
    echo "  ОШИБКА обновления (код $code, строка $line)."
    echo "  Ваши сохранения не затронуты."
    echo "  Подробный лог: $LOG_FILE"
    echo "================================================================"
    if [[ -f "$LOG_FILE" ]]; then
        echo ""
        echo "Последние строки лога:"
        tail -n 20 "$LOG_FILE" | sed 's/^/  | /'
    fi
    notify_macos "Корсары: ошибка обновления" "Подробности в окне Терминала и в updater.log"
    pause_if_interactive
    exit "$code"
}

trap cleanup EXIT
trap 'on_error $LINENO' ERR

log_msg() {
    echo "$*"
    if [[ "$DRY_RUN" -eq 0 ]]; then
        printf '[%s] %s\n' "$(date '+%H:%M:%S')" "$*" >> "$LOG_FILE"
    fi
}

if [[ "$DRY_RUN" -eq 0 ]]; then
    {
        echo ""
        echo "=== Updater started $(date '+%Y-%m-%d %H:%M:%S') (pid=$$) ==="
    } >> "$LOG_FILE"
fi

echo "================================================================"
echo "  Corsairs Remaster — автообновление с GitHub"
echo "================================================================"
echo ""
echo "  ВАЖНО:"
echo "  • НЕ закрывайте это окно до завершения обновления."
echo "  • НЕ запускайте игру вручную — она откроется сама."
echo "  • Ваши сохранения и настройки в безопасности."
echo ""
echo "================================================================"
echo ""

write_state "1/6 Проверка системы"

# 1. System checks and waiting for game exit
log_msg "[1/6] Проверка системы и закрытия игры..."

if [[ "$(uname -m)" != "arm64" ]]; then
    echo "Поддерживается только Apple Silicon (arm64)." >&2
    exit 1
fi

macos_major=$(sw_vers -productVersion | awk -F. '{print $1}')
if [[ -z "$macos_major" || "$macos_major" -lt 15 ]]; then
    echo "Требуется macOS 15 или новее (обнаружена $(sw_vers -productVersion))." >&2
    exit 1
fi

if [[ "$DRY_RUN" -eq 0 ]]; then
    wait_deadline=$(( $(date +%s) + 30 ))
    while true; do
        running=0
        if [[ -n "$WAIT_PID" ]] && kill -0 "$WAIT_PID" 2>/dev/null; then
            running=1
        fi
        if pgrep -x "metal-engine" >/dev/null 2>&1; then
            running=1
        fi
        if [[ "$running" -eq 0 ]]; then
            break
        fi
        if [[ "$(date +%s)" -ge "$wait_deadline" ]]; then
            echo "  Игра всё ещё работает. Закройте её (Cmd + Q) и нажмите Enter."
            if [[ -t 0 ]]; then
                read -r _ || true
                wait_deadline=$(( $(date +%s) + 30 ))
            else
                echo "Не удалось дождаться закрытия metal-engine." >&2
                exit 1
            fi
        else
            sleep 0.5
        fi
    done
fi

if [[ "$APP_PATH" != "$DEFAULT_APP" ]]; then
    log_msg "  Установщик обновляет стандартный путь: $DEFAULT_APP"
    if [[ ! -d "$DEFAULT_APP" ]]; then
        echo "Переместите «Corsairs Remaster.app» в папку /Applications и повторите обновление." >&2
        exit 1
    fi
    APP_PATH="$DEFAULT_APP"
fi

if [[ ! -f "$APP_PATH/Contents/Info.plist" ]]; then
    echo "Не найдено установленное приложение: $APP_PATH" >&2
    echo "Сначала распакуйте базовую сборку и перенесите её в /Applications." >&2
    exit 1
fi

found_bid=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$APP_PATH/Contents/Info.plist" 2>/dev/null || echo "")
if [[ "$found_bid" != "$BUNDLE_ID" ]]; then
    echo "Неожиданный CFBundleIdentifier ($found_bid) в $APP_PATH (ожидался $BUNDLE_ID)." >&2
    exit 1
fi

free_kb=$(df -Pk "$HOME" | awk 'NR==2 {print $4}')
if [[ -z "$free_kb" || "$free_kb" -lt "$MIN_FREE_KB" ]]; then
    free_gb=$(( ${free_kb:-0} / 1024 / 1024 ))
    echo "Недостаточно свободного места на диске: доступно ~${free_gb} ГБ, нужно минимум 12 ГБ." >&2
    exit 1
fi
log_msg "  OK: Apple Silicon, macOS $(sw_vers -productVersion), приложение найдено."

# 2. Xcode Command Line Tools check
echo ""
write_state "2/6 Проверка Xcode Command Line Tools"
log_msg "[2/6] Проверка инструментов сборки (Xcode Command Line Tools)..."

has_clt() {
    xcode-select -p >/dev/null 2>&1 \
        && xcrun --find clang++ >/dev/null 2>&1 \
        && xcrun --find git >/dev/null 2>&1 \
        && xcrun --find python3 >/dev/null 2>&1
}

if ! has_clt; then
    if [[ "$DRY_RUN" -eq 1 ]]; then
        echo "MISSING: Xcode Command Line Tools (запустите: xcode-select --install)" >&2
        exit 1
    fi
    echo "  Нужны Xcode Command Line Tools (ставятся один раз; полный Xcode не нужен)."
    echo "  Открываю окно установки Apple — нажмите «Установить» и дождитесь окончания..."
    xcode-select --install 2>/dev/null || true
    while ! has_clt; do
        printf '  После завершения установки Apple Command Line Tools нажмите Enter...'
        read -r _ || exit 1
    done
fi
log_msg "  OK: $(xcode-select -p)"

# Choose repository workspace (avoid spaces in CMake/Ninja build paths).
REPO_DIR="$HOME/.cache/corsairs-remaster-updater/repo"
MANAGED_REPO=1
if [[ -d "$HOME/Corsairs-Remaster/.git" ]]; then
    existing_origin=$(git -C "$HOME/Corsairs-Remaster" remote get-url origin 2>/dev/null || echo "")
    if [[ "$existing_origin" =~ github\.com[:/]veloxico/Corsairs-Remaster(\.git)?$ ]]; then
        REPO_DIR="$HOME/Corsairs-Remaster"
        MANAGED_REPO=0
    fi
fi

if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "DRY RUN OK: app=$APP_PATH repo=$REPO_DIR managed=$MANAGED_REPO"
    exit 0
fi

# Fast preflight check against Contents/Resources/build-info.json before cloning anything
BUILD_INFO_JSON="$APP_PATH/Contents/Resources/build-info.json"
installed_time=0
if [[ -f "$BUILD_INFO_JSON" ]]; then
    installed_time=$(python3 -c 'import json, sys; print(int(json.load(open(sys.argv[1])).get("commit_time") or 0))' "$BUILD_INFO_JSON" 2>/dev/null || echo 0)
    remote_main_sha=$(git ls-remote "$REPO_URL" "refs/heads/$UPDATE_BRANCH" 2>/dev/null | awk 'NR==1 {print tolower($1)}' || true)
    if [[ "$remote_main_sha" =~ ^[0-9a-f]{40}$ ]]; then
        up_to_date_sha=$(python3 - "$BUILD_INFO_JSON" "$remote_main_sha" <<'PYCHECK' 2>/dev/null || true
import json, sys

info = json.loads(open(sys.argv[1], "rb").read())
remote_sha = sys.argv[2].strip().lower()
commit = str(info.get("git_commit", "")).strip().lower()
base = str(info.get("git_base", "")).strip().lower()
ancestors = {str(x).strip().lower() for x in info.get("ancestors", []) if x}
if commit:
    ancestors.add(commit)
if base:
    ancestors.add(base)
if remote_sha in ancestors:
    print((commit or remote_sha)[:7])
PYCHECK
)
        if [[ -n "$up_to_date_sha" ]]; then
            cleanup
            set_title "Корсары — версия актуальна ($up_to_date_sha)"
            log_msg "  Установлена актуальная версия ($up_to_date_sha) — обновление не требуется."
            if [[ -n "$WAIT_PID" ]]; then
                open -a "$APP_PATH"
            fi
            exit 0
        fi
    fi
fi

# 3. Clone or fast-forward repository + submodules
echo ""
write_state "3/6 Скачивание обновлений с GitHub"
log_msg "[3/6] Получение свежего кода с GitHub..."

# Nothing from a new revision may reach the disk or run before this passes.
require_trusted_release() {
    local repo="$1" revision="$2" released
    if ! verify_release "$repo" "$revision"; then
        log_msg "  СТОП: у обновления нет подписи владельца. Ничего не установлено."
        return 1
    fi
    # A genuine but older release must not replace a newer game.
    released=$(git -C "$repo" show -s --format=%ct "$revision")
    if (( released < installed_time )); then
        log_msg "  СТОП: предложенная версия старше установленной. Ничего не установлено."
        return 1
    fi
    log_msg "  OK: подпись обновления проверена."
}

# Past investigations (over 1 GB) are not needed to build the game. With a partial
# clone, files left out here are not downloaded either.
skip_evidence() {
    git -C "$1" sparse-checkout set --no-cone '/*' '!/docs/evidence/' 2>&1 | tee -a "$LOG_FILE"
}

if [[ ! -d "$REPO_DIR/.git" ]]; then
    # The folder gets its final name only when complete, so an interrupted download
    # cannot be mistaken for a workspace with local edits next time.
    fresh="$REPO_DIR.part"
    mkdir -p "$(dirname "$REPO_DIR")"
    rm -rf "$REPO_DIR" "$fresh"
    git clone --depth 1 --filter=blob:none --single-branch --branch "$UPDATE_BRANCH" --no-checkout --progress "$REPO_URL" "$fresh" 2>&1 | tee -a "$LOG_FILE"
    require_trusted_release "$fresh" HEAD || { rm -rf "$fresh"; exit 1; }
    skip_evidence "$fresh"
    git -C "$fresh" checkout --progress "$UPDATE_BRANCH" 2>&1 | tee -a "$LOG_FILE"
    git -C "$fresh" submodule update --init --recursive --depth 1 2>&1 | tee -a "$LOG_FILE"
    mv "$fresh" "$REPO_DIR"
else
    cd "$REPO_DIR"
    if [[ -n "$(git status --porcelain)" ]]; then
        echo "В репозитории $REPO_DIR есть несохранённые локальные изменения." >&2
        echo "Сохраните или откатите их вручную, либо удалите $REPO_DIR и запустите обновление снова." >&2
        exit 1
    fi
    if [[ "$MANAGED_REPO" -eq 1 ]]; then
        # A workspace left by the original project keeps its cache but follows this repository.
        git remote set-url origin "$REPO_URL"
        git fetch --depth 1 origin "$UPDATE_BRANCH" 2>&1 | tee -a "$LOG_FILE"
        require_trusted_release "$REPO_DIR" FETCH_HEAD || exit 1
        skip_evidence "$REPO_DIR"
        git checkout -B "$UPDATE_BRANCH" FETCH_HEAD 2>&1 | tee -a "$LOG_FILE"
    else
        git fetch origin "$UPDATE_BRANCH" 2>&1 | tee -a "$LOG_FILE"
        require_trusted_release "$REPO_DIR" FETCH_HEAD || exit 1
        if ! git merge-base --is-ancestor HEAD FETCH_HEAD 2>/dev/null; then
            echo "Локальная ветка в $REPO_DIR разошлась с origin/$UPDATE_BRANCH; автоматический fast-forward остановлен." >&2
            exit 1
        fi
        git merge --ff-only FETCH_HEAD 2>&1 | tee -a "$LOG_FILE"
    fi
    git submodule update --init --recursive 2>&1 | tee -a "$LOG_FILE"
fi

cd "$REPO_DIR"
target_rev=$(git rev-parse --short HEAD)
log_msg "  OK: код обновлён до коммита $target_rev."

# 4. Ensure pinned build inputs exist and verify integrity
echo ""
write_state "4/6 Проверка зависимостей сборки"
log_msg "[4/6] Проверка зависимостей сборки..."

if [[ ! -f "$REPO_DIR/experiments/native-metal/inputs/manifest.json" ]]; then
    tmp_tar="$REPO_DIR/.build-inputs.tar.gz.part"
    rm -f "$tmp_tar"
    log_msg "  Скачиваю архив зависимостей (~238 МБ, скачивается один раз)..."
    curl -fL --progress-bar -o "$tmp_tar" "$INPUTS_URL"
    actual_sha=$(shasum -a 256 "$tmp_tar" | awk '{print $1}')
    if [[ "$actual_sha" != "$INPUTS_SHA256" ]]; then
        rm -f "$tmp_tar"
        echo "Ошибка контрольной суммы build-inputs.tar.gz: получено $actual_sha, ожидалось $INPUTS_SHA256." >&2
        exit 1
    fi
    log_msg "  Распаковываю зависимости..."
    tar -xzf "$tmp_tar" -C "$REPO_DIR/experiments/native-metal"
    rm -f "$tmp_tar"
fi

python3 "$REPO_DIR/tools/prepare_metal_inputs.py" --check >> "$LOG_FILE" 2>&1
log_msg "  OK: зависимости проверены."

# 5. Build engine, stage resources, and update /Applications bundle with live progress
echo ""
write_state "5/6 Сборка движка и установка обновления"
log_msg "[5/6] Сборка движка и установка обновления в /Applications..."
echo "  (При первой сборке обычно 2–5 минут, следующие обновления — 15–30 секунд.)"
echo "  (Не закрывайте окно и не открывайте игру вручную — она запустится сама.)"

STAGE_OUT="$REPO_DIR/experiments/native-metal/.cache/.updater-stage.log"
BUILD_LOG="$REPO_DIR/experiments/native-metal/.cache/build.log"
CONF_LOG="$REPO_DIR/experiments/native-metal/.cache/configure.log"
mkdir -p "$(dirname "$STAGE_OUT")"
: > "$STAGE_OUT"
step_start=$(date +%s)

# Live progress monitor: parses Ninja [done/total] from build.log and stage milestones
(
    render_bar() {
        local pct=$1
        local filled=$(( pct * 20 / 100 ))
        local empty=$(( 20 - filled ))
        local bar=""
        local i
        for (( i=0; i<filled; i++ )); do bar+="█"; done
        for (( i=0; i<empty; i++ )); do bar+="░"; done
        printf '%s' "$bar"
    }

    last_printed=""
    while true; do
        elapsed=$(( $(date +%s) - step_start ))
        mins=$(( elapsed / 60 ))
        secs=$(( elapsed % 60 ))
        timer=$(printf '%02d:%02d' "$mins" "$secs")

        status="Подготовка..."
        if grep -q "Engine resource delivery completed\|Played app engine:" "$STAGE_OUT" 2>/dev/null; then
            status="Завершение установки и подпись приложения..."
        elif grep -q "Applied to native-metal" "$STAGE_OUT" 2>/dev/null; then
            status="Установка движка и подпись приложения..."
        elif grep -q "Mach-O 64-bit executable" "$STAGE_OUT" 2>/dev/null; then
            status="Обновление игровых скриптов и ресурсов..."
        elif [[ -f "$BUILD_LOG" ]] && [[ "$(stat -f %m "$BUILD_LOG" 2>/dev/null || echo 0)" -ge "$step_start" ]]; then
            progress=$(awk '/^\[[0-9]+\/[0-9]+\]/ { line=$1 } END { print line }' "$BUILD_LOG" 2>/dev/null || true)
            if [[ "$progress" =~ ^\[([0-9]+)/([0-9]+)\]$ ]]; then
                done_n="${BASH_REMATCH[1]}"
                total_n="${BASH_REMATCH[2]}"
                if [[ "$total_n" -gt 0 ]]; then
                    pct=$(( done_n * 100 / total_n ))
                    (( pct > 100 )) && pct=100
                    bar=$(render_bar "$pct")
                    status="Сборка движка: [$bar] ${pct}% (${done_n}/${total_n})"
                fi
            else
                status="Компиляция движка..."
            fi
        elif [[ -f "$CONF_LOG" ]] && [[ "$(stat -f %m "$CONF_LOG" 2>/dev/null || echo 0)" -ge "$step_start" ]]; then
            status="Настройка сборки (CMake)..."
        fi

        line_text="  ${status} · прошло ${timer}"
        if [[ "$IS_TTY" -eq 1 ]]; then
            printf '\r\033[K%s' "$line_text"
            printf '\033]0;Корсары — %s (%s)\007' "$status" "$timer"
        elif [[ "$status" != "$last_printed" ]]; then
            echo "$line_text"
            last_printed="$status"
        fi
        sleep 1
    done
) &
MONITOR_PID=$!

stage_rc=0
"$REPO_DIR/experiments/native-metal/run.sh" --stage-only > "$STAGE_OUT" 2>&1 || stage_rc=$?

kill "$MONITOR_PID" 2>/dev/null || true
wait "$MONITOR_PID" 2>/dev/null || true
MONITOR_PID=""
cat "$STAGE_OUT" >> "$LOG_FILE"

if [[ "$IS_TTY" -eq 1 ]]; then
    printf '\r\033[K'
fi

if [[ "$stage_rc" -ne 0 ]]; then
    echo "  Сборка/установка завершилась с ошибкой (код $stage_rc)." >&2
    exit "$stage_rc"
fi
log_msg "  OK: движок собран и установлен в /Applications."

# 6. Verify delivery, signature, clear quarantine, and relaunch
echo ""
write_state "6/6 Проверка и запуск игры"
log_msg "[6/6] Проверка целостности и запуск игры..."

python3 "$REPO_DIR/tools/sync_metal_gameplay.py" check >> "$LOG_FILE" 2>&1
codesign --verify --deep --strict "$APP_PATH" >> "$LOG_FILE" 2>&1
xattr -cr "$APP_PATH" 2>/dev/null || true

cleanup
set_title "Корсары — обновление завершено ($target_rev)"
notify_macos "Корсары обновлены ($target_rev)" "Запускаю игру..."

echo ""
echo "================================================================"
echo "  Готово! Установлено обновление (коммит $target_rev)."
echo "  Запускаю Corsairs Remaster..."
echo "  Это окно можно закрыть."
echo "================================================================"

open -a "$APP_PATH"
sleep 2
exit 0
