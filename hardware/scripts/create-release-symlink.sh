#!/usr/bin/env bash

set -euo pipefail

if [[ $# -ne 2 ]]; then
  echo "Usage: $0 <project-path> <release-root>" >&2
  exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPOSITORY_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
PROJECT_RELATIVE_PATH="$1"
RELEASE_ROOT="$(cd "$2" && pwd)"
PROJECT_DIRECTORY="$REPOSITORY_ROOT/projects/$PROJECT_RELATIVE_PATH"
RELEASE_DIRECTORY="$RELEASE_ROOT/$PROJECT_RELATIVE_PATH"

if [[ ! -d "$PROJECT_DIRECTORY" ]]; then
  echo "Project directory does not exist: $PROJECT_DIRECTORY" >&2
  exit 1
fi

if [[ ! -d "$RELEASE_DIRECTORY" ]]; then
  echo "Release directory does not exist: $RELEASE_DIRECTORY" >&2
  exit 1
fi

RELATIVE_RELEASE_DIRECTORY="$(python3 - "$PROJECT_DIRECTORY" "$RELEASE_DIRECTORY" <<'PY'
import os
import sys

print(os.path.relpath(sys.argv[2], sys.argv[1]))
PY
)"

ln -s "$RELATIVE_RELEASE_DIRECTORY" "$PROJECT_DIRECTORY/release"
