"""Opaque-box 4-tier E2E performance & MetalFX test suite for Corsairs Native Metal."""

from __future__ import annotations

from pathlib import Path

__version__ = "0.1.0"

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "tools"
NATIVE_METAL_DIR = REPO_ROOT / "experiments" / "native-metal"
DEFAULT_INSTALLED_APP = Path("/Applications/Corsairs Remaster.app")
DEFAULT_STAGED_APP = NATIVE_METAL_DIR / ".cache" / "CorsairsMetal.app"
DEFAULT_LIVE_USER_DIR = Path.home() / "Library" / "Application Support" / "Iddictive Corsairs"
DEFAULT_E2E_OUT_ROOT = NATIVE_METAL_DIR / ".cache" / "diagnostics" / "e2e"

BASELINE_SAMPLE_PATH = (
    NATIVE_METAL_DIR / ".cache" / "diagnostics" / "game-20261113-165614-62295.sample.txt"
)
BASELINE_MEASUREMENTS_PATH = (
    REPO_ROOT / "docs" / "evidence" / "sea-light-frame-pacing-20261123" / "measurements.json"
)
BASELINE_FRAME_TIMES_PATH = (
    REPO_ROOT / "docs" / "evidence" / "sea-light-frame-pacing-20261123" / "frame-times.csv"
)

TARGET_SAVE_PROFILE = "Кампот"
TARGET_SAVE_NAME = "Пуэрто-Рико - море"

NATIVE_WIDTH = 2056
NATIVE_HEIGHT = 1329
TARGET_FPS = 120.0
TARGET_MEAN_MS = 8.33
TARGET_SALVO_P95_MS = 16.67
TARGET_SALVO_P99_MS = 16.67

# Documented Nov 13 baseline hotspot counts from game-20261113-165614-62295.sample.txt
# (Main Thread root = 1291 samples). Used as fallback if .cache baseline is cleaned.
BASELINE_SAMPLE_HOTSPOTS = {
    "main_thread_samples": 1291,
    "non_idle_samples": 4173,
    "SEA::EnvMap_Render": {"main_first_hit": 86, "main_pct": 6.66},
    "TOUCH::TouchIsland": {"main_first_hit": 76, "main_pct": 5.89},
    "TOUCH::IsIntersectIsland": {"main_first_hit": 21, "main_pct": 1.63},
    "Sailors::Realize": {"main_first_hit": 54, "main_pct": 4.18, "top_site": 40},
    "SHIP::Realize": {"main_first_hit": 104, "direct_main_first_hit": 71, "main_pct": 8.06},
    "SAIL::Realize": {"main_first_hit": 43, "main_pct": 3.33},
    "ISLAND::Realize": {"main_first_hit": 18, "main_pct": 1.39},
    "ROPE::Realize": {"main_first_hit": 17, "main_pct": 1.32},
    "ShipTracks::ShipTrack::Execute": {"main_first_hit": 120, "main_pct": 9.30},
    "convex::clip": {"all_threads_first_hit": 365},
    "convex::touching": {"all_threads_first_hit": 300},
    "convex::reconnect": {"all_threads_first_hit": 32},
    "storm_ship_laser::linearSplit": {"all_threads_first_hit": 300},
    "mi_new": {"all_threads_self": 186},
}
