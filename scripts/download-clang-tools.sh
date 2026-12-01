#!/bin/bash

set -eo pipefail

SCRIPT_DIR=$(cd "$( dirname "${BASH_SOURCE[0]}" )" && pwd)

# guess OS_TYPE if not provided
if [ -z "$OS_TYPE" ]; then
  case "$(uname -s | tr '[:upper:]' '[:lower:]')" in
    cygwin_nt*|mingw*|msys_nt*)
      OS_TYPE="windows"
      ;;
    linux*)
      if [ "$(ldd /bin/ls | grep -m1 'musl')" ]; then
        OS_TYPE="linux-musl"
      else
        OS_TYPE="linux-glibc"
      fi
      ;;
    darwin*)
      OS_TYPE="macos"
      ;;
  esac
fi

function DownloadClangTool {
    if [ "$OS_TYPE" = "windows"  ]; then
        FILENAME=$1.exe
    else
        FILENAME=$1
    fi

    CLANG_TOOLS_REPO=cpp-linter/clang-tools-static-binaries
    CLANG_TOOLS_VERSION=23.1.6
    CLANG_TOOLS_MAJOR=${CLANG_TOOLS_VERSION%%.*}
    # The source commit is recorded in the pinned release's build provenance.
    CLANG_TOOLS_BUILD_COMMIT=6ac579e2048c5fb8503bee9f0609367167fe6d1f
    case "$OS_TYPE" in
        "linux-glibc")
            # The static binary runs in the Ubuntu 18.04 build image.
            ASSET_PLATFORM=linux-amd64
            ;;
        "macos")
            ASSET_PLATFORM=macos-arm64
            ;;
        "windows")
            ASSET_PLATFORM=windows-amd64.exe
            ;;
        *)
            echo "Set the operating system type using the OS_TYPE environment variable. Supported values: linux-glibc, macos, windows." >&2
            exit 1
            ;;
    esac

    cd "$SCRIPT_DIR/.."
    ARTIFACT_DIR=bin/artifacts
    mkdir -p "$ARTIFACT_DIR"
    TOOL_FILE=$(mktemp "$ARTIFACT_DIR/clang-tool.XXXXXX")
    trap 'rm -f -- "$TOOL_FILE"' EXIT

    curl --fail --location --retry 5 --output "$TOOL_FILE" \
        "https://github.com/$CLANG_TOOLS_REPO/releases/download/llvm-$CLANG_TOOLS_VERSION/$1-${CLANG_TOOLS_MAJOR}_$ASSET_PLATFORM"
    gh attestation verify "$TOOL_FILE" \
        --repo "$CLANG_TOOLS_REPO" \
        --signer-workflow "$CLANG_TOOLS_REPO/.github/workflows/build.yml" \
        --source-digest "$CLANG_TOOLS_BUILD_COMMIT"

    chmod +x "$TOOL_FILE"
    mv -f -- "$TOOL_FILE" "$ARTIFACT_DIR/$FILENAME"
}

DownloadClangTool "clang-format"
