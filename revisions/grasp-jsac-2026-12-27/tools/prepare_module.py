"""Install a frozen GRASP source variant into a NEW module directory."""

import argparse
import hashlib
import json
import shutil
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--variant", choices=["radio", "cache"], default="radio")
    args = parser.parse_args()
    release = Path(__file__).resolve().parents[1]
    output = args.output.resolve()
    if output.exists():
        parser.error("The output must not exist; preserve existing modules/checkouts.")
    shutil.copytree(release / "module", output)
    if args.variant == "cache":
        patch = release / "frozen-artifact" / "call-scoped-cache"
        for name in ["oran-cmm-conflict-triage-nr.cc", "grasp-cycle-repository.h"]:
            shutil.copy2(patch / name, output / "model" / name)
    models = release / "frozen-artifact" / "models"
    for name in ["kpi_response_rsrp_nr.onnx", "kpi_response_rsrp_lstm_nr.onnx"]:
        shutil.copy2(models / name, output / "examples" / name)
    controller = output / "model" / "oran-cmm-conflict-triage-nr.cc"
    provenance = {
        "variant": args.variant,
        "controller_sha256": hashlib.sha256(controller.read_bytes()).hexdigest(),
        "source_release": "grasp-jsac-2026-12-27",
        "scope": "Source assembly only; no simulation or independent build implied.",
    }
    (output / "GRASP_INSTALL_PROVENANCE.json").write_text(
        json.dumps(provenance, indent=2) + "\n"
    )
    print(f"Prepared {args.variant} source in {output}")
    print(f"Controller SHA256: {provenance['controller_sha256']}")


if __name__ == "__main__":
    main()
