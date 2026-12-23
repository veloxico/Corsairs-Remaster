#!/usr/bin/env python3
"""Export, optimize, and verify one public macOS DMG release; discard all packaging scratch."""
from __future__ import annotations

import argparse
import errno
import json
import os
from pathlib import Path
import shutil
import subprocess

from cli_progress import (
    ProgressReporter,
    copy_file_with_progress,
    format_bytes,
    run_hdiutil_with_progress,
    run_quiet,
)
from export_metal_app import (
    DEFAULT_APP_NAME,
    DISPLAY_NAME,
    check_active_game,
    estimate_app_bytes,
    export_bundle,
    validate_inputs,
)
from metal_storage import ensure_space, file_digest, owned_output, scratch_output


ROOT = Path(__file__).resolve().parents[1]
VALID_DMG_FORMATS = ("ULMO", "ULFO", "UDZO")


def publish_archive(
    archive: Path,
    output: Path,
    expected_sha256: str,
    *,
    step: tuple[int, int] | None = None,
) -> None:
    """Publish only the verified final DMG to the handoff destination."""
    try:
        os.link(archive, output)
        reporter = ProgressReporter(f"Publish DMG -> {output.name}", step=step)
        reporter.finish(f"hardlinked ({format_bytes(output.stat().st_size)})")
    except OSError as error:
        if error.errno != errno.EXDEV:
            raise
        with owned_output(output, "file"):
            copy_file_with_progress(
                archive,
                output,
                label=f"Publish DMG -> {output.name}",
                step=step,
            )
            digest_reporter = ProgressReporter(f"Verify published SHA-256 ({output.name})")
            actual = file_digest(output).hex()
            digest_reporter.finish("verified")
            if actual != expected_sha256:
                raise RuntimeError("Cross-volume DMG copy failed SHA-256 verification")


def package(
    output: Path,
    changelog: Path,
    installation_text: Path,
    *,
    dmg_format: str = "ULFO",
    optimize: bool = True,
    verbose: bool = False,
) -> None:
    output = output.absolute()
    dist = ROOT / "dist"
    receipt = output.with_suffix(".receipt.json")
    if output.suffix != ".dmg":
        raise ValueError("Release output must be a new .dmg")
    if dmg_format not in VALID_DMG_FORMATS:
        raise ValueError(f"Unsupported DMG format {dmg_format}; choose from {', '.join(VALID_DMG_FORMATS)}")
    resolved = output.resolve()
    if (resolved.is_relative_to(ROOT.resolve())
            and resolved != dist.resolve() / "Corsairs-Remaster-macOS.dmg"):
        raise ValueError(
            "Local release output is dist/Corsairs-Remaster-macOS.dmg; "
            "use the handoff destination for distribution, not versioned local copies"
        )
    if output.exists() or output.is_symlink() or receipt.exists() or receipt.is_symlink():
        raise FileExistsError("DMG or receipt already exists; choose a new output")
    for source in (changelog, installation_text):
        if not source.is_file():
            raise ValueError(f"Missing release text: {source.name}")
    check_active_game(ROOT)
    inputs = validate_inputs(ROOT)
    payload_bound = (estimate_app_bytes(inputs) + changelog.stat().st_size
                     + installation_text.stat().st_size)
    # Staged payload + DMG image coexist briefly; 1 GiB covers filesystem metadata slack.
    reserve = 2 * payload_bound + 1024 ** 3
    ensure_space(reserve, path=dist)
    ensure_space(payload_bound, path=output.parent)
    output.parent.mkdir(parents=True, exist_ok=True)
    state = {
        "status": "failed",
        "archive": output.name,
        "format": dmg_format,
        "optimized": optimize,
        "required_workspace_bytes": reserve,
        "phase": "export",
    }
    with receipt.open("x", encoding="utf-8") as report:
        try:
            with scratch_output(dist, ".metal-release-") as work:
                payload = work / "payload"
                payload.mkdir()
                total_steps = 6
                opt_summary = export_bundle(
                    payload / DEFAULT_APP_NAME,
                    ROOT,
                    optimize=optimize,
                    verbose=verbose,
                    step=(1, total_steps),
                )
                if opt_summary is not None:
                    state["optimization"] = opt_summary
                os.symlink("/Applications", payload / "Applications")
                shutil.copy2(changelog, payload / "Что изменилось.md")
                shutil.copy2(installation_text, payload / "Установка.txt")

                dmg_path = work / output.name
                state["phase"] = "hdiutil-create"
                run_hdiutil_with_progress(
                    [
                        "/usr/bin/hdiutil", "create",
                        "-volname", DISPLAY_NAME,
                        "-srcfolder", str(payload),
                        "-ov",
                        "-format", dmg_format,
                        str(dmg_path),
                    ],
                    label=f"Create {dmg_format} DMG ({dmg_path.name})",
                    step=(2, total_steps),
                    verbose=verbose,
                )

                state["phase"] = "hdiutil-verify"
                run_hdiutil_with_progress(
                    ["/usr/bin/hdiutil", "verify", str(dmg_path)],
                    label="Verify DMG checksum",
                    step=(3, total_steps),
                    verbose=verbose,
                )
                dmg_bytes = dmg_path.stat().st_size
                hash_rep = ProgressReporter("Compute DMG SHA-256", step=(4, total_steps))
                dmg_sha256 = file_digest(dmg_path).hex()
                hash_rep.finish(f"{format_bytes(dmg_bytes)}")
                state["bytes"] = dmg_bytes
                state["sha256"] = dmg_sha256

                mount_dir = work / "mounted"
                mount_dir.mkdir()
                state["phase"] = "mount-verify"
                mount_rep = ProgressReporter("Verify mounted app & stage", total=3.0, step=(5, total_steps))
                run_quiet(
                    [
                        "/usr/bin/hdiutil", "attach", str(dmg_path),
                        "-mountpoint", str(mount_dir),
                        "-nobrowse", "-readonly", "-quiet",
                    ],
                    label="hdiutil attach",
                    verbose=verbose,
                )
                try:
                    app = mount_dir / DEFAULT_APP_NAME
                    if not app.is_dir():
                        raise RuntimeError("Mounted DMG is missing application bundle")
                    app_link = mount_dir / "Applications"
                    if not app_link.is_symlink() or os.readlink(app_link) != "/Applications":
                        raise RuntimeError("Mounted DMG is missing /Applications symlink")
                    mount_rep.update(1.0, detail="verifying signature")

                    state["phase"] = "signature"
                    run_quiet(
                        ["/usr/bin/codesign", "--verify", "--deep", "--strict", str(app)],
                        label="codesign verify",
                        verbose=verbose,
                    )
                    mount_rep.update(2.0, detail="testing relocated stage")

                    state["phase"] = "relocated-stage"
                    run_quiet(
                        [
                            str(app / "Contents/MacOS/launch"),
                            "--stage-only",
                            "--user-dir", str(work / "isolated-profile"),
                        ],
                        label="launch --stage-only",
                        verbose=verbose,
                    )
                    mount_rep.update(3.0, detail="complete")
                finally:
                    run_quiet(
                        ["/usr/bin/hdiutil", "detach", str(mount_dir), "-quiet"],
                        label="hdiutil detach",
                        verbose=verbose,
                        check=False,
                    )
                mount_rep.finish("signature & stage OK")

                state["phase"] = "publish"
                publish_archive(dmg_path, output, dmg_sha256, step=(6, total_steps))
                state.update(status="complete", phase="complete")
        except BaseException as error:
            state["error_type"] = type(error).__name__
            state["error"] = str(error)
            raise
        finally:
            json.dump(state, report, ensure_ascii=False, indent=2)
            report.write("\n")
    print(f"Verified DMG release: {output} ({state['bytes'] / (1024 ** 3):.2f} GiB, sha256={state['sha256']})")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--output",
        type=Path,
        default=ROOT / "dist/Corsairs-Remaster-macOS.dmg",
        help="New public .dmg path (default: dist/Corsairs-Remaster-macOS.dmg)",
    )
    parser.add_argument(
        "--format",
        dest="dmg_format",
        choices=VALID_DMG_FORMATS,
        default="ULFO",
        help="hdiutil DMG compression format: ULFO (LZFSE, multi-core fast default), ULMO (LZMA, smallest/slow), UDZO (zlib)",
    )
    parser.add_argument(
        "--no-optimize",
        action="store_true",
        help="Skip RESOURCE/ optimization before building the DMG",
    )
    parser.add_argument("--changelog", type=Path, default=ROOT / "docs/changelog-ru.md")
    parser.add_argument(
        "--installation-text",
        type=Path,
        default=ROOT / "docs/install-ru.txt",
        help="Player installation text (default: docs/install-ru.txt)",
    )
    parser.add_argument("--verbose", action="store_true", help="Stream detailed subprocess output")
    args = parser.parse_args()
    try:
        package(
            args.output,
            args.changelog,
            args.installation_text,
            dmg_format=args.dmg_format,
            optimize=not args.no_optimize,
            verbose=args.verbose,
        )
    except (OSError, RuntimeError, ValueError, AssertionError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Release failed: {type(error).__name__}: {error}; see the output receipt if created.\n")


if __name__ == "__main__":
    main()
