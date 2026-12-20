"""Run the state API code generator without installing the package."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from astrosim_stateapi_codegen import cli

if __name__ == "__main__":
    raise SystemExit(cli.main())
