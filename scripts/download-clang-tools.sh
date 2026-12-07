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
    # renovate: datasource=github-releases
    CLANG_TOOLS_RELEASE=llvm-23.1.6-2
    CLANG_TOOLS_VERSION=${CLANG_TOOLS_RELEASE#llvm-}
    CLANG_TOOLS_MAJOR=${CLANG_TOOLS_VERSION%%.*}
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
    ASSET_NAME="$1-${CLANG_TOOLS_MAJOR}_$ASSET_PLATFORM"
    DOWNLOAD_DIR=$(mktemp -d "$ARTIFACT_DIR/clang-tool.XXXXXX")
    TOOL_FILE="$DOWNLOAD_DIR/$ASSET_NAME"
    trap 'rm -f -- "$TOOL_FILE"; rmdir -- "$DOWNLOAD_DIR"' EXIT

    curl --fail --location --retry 5 --output "$TOOL_FILE" \
        "https://github.com/$CLANG_TOOLS_REPO/releases/download/$CLANG_TOOLS_RELEASE/$ASSET_NAME"
    gh release verify-asset "$CLANG_TOOLS_RELEASE" "$TOOL_FILE" --repo "$CLANG_TOOLS_REPO"
    gh attestation verify "$TOOL_FILE" \
        --repo "$CLANG_TOOLS_REPO" \
        --signer-workflow "$CLANG_TOOLS_REPO/.github/workflows/build.yml"

    chmod +x "$TOOL_FILE"
    mv -f -- "$TOOL_FILE" "$ARTIFACT_DIR/$FILENAME"
}

DownloadClangTool "clang-format"
