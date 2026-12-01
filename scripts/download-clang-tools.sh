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

    # Pinned wheels from https://pypi.org/project/clang-format/17.0.6/#files.
    case "$OS_TYPE" in
        "linux-glibc")
            WHEEL_URL=https://files.pythonhosted.org/packages/89/df/5296c3eca534eedef32813cd38b3436c86f0eabcda2238060f73e45ef37d/clang_format-17.0.6-py2.py3-none-manylinux_2_17_x86_64.manylinux2014_x86_64.whl
            WHEEL_SHA256=2a1323ca5322e0dead521223155fe2ae1ba81d50abab8e20aaac28f6a94f23b9
            ;;
        "macos")
            WHEEL_URL=https://files.pythonhosted.org/packages/5b/0a/d112aea9f0272e2c5558a2e9cf50229c846892dadf585f2a98fa0ba22385/clang_format-17.0.6-py2.py3-none-macosx_11_0_arm64.whl
            WHEEL_SHA256=195014a589fde9e2bec447ee1f2efd31f8c9f773b10aa66b510beae6997e6bc5
            ;;
        "windows")
            WHEEL_URL=https://files.pythonhosted.org/packages/a1/43/dd9dbd0191022ee1eeed7a48f3881f92abb68528f688f20a8659536ce8df/clang_format-17.0.6-py2.py3-none-win_amd64.whl
            WHEEL_SHA256=9407f0f4cb5a26b96af38bb2261f1c4015127f4d87ce46a61bb3a3c2a3d4f3cc
            ;;
        *)
            echo "Set the operating system type using the OS_TYPE environment variable. Supported values: linux-glibc, macos, windows." >&2
            exit 1
            ;;
    esac

    cd "$SCRIPT_DIR/.."
    ARTIFACT_DIR=bin/artifacts
    mkdir -p "$ARTIFACT_DIR"
    DOWNLOAD_DIR=$(mktemp -d "$ARTIFACT_DIR/clang-format.XXXXXX")
    WHEEL_FILE="$DOWNLOAD_DIR/clang-format.whl"
    TOOL_FILE="$DOWNLOAD_DIR/$FILENAME"
    trap 'rm -f -- "$WHEEL_FILE" "$TOOL_FILE"; rmdir -- "$DOWNLOAD_DIR"' EXIT

    curl --fail --location --retry 5 --output "$WHEEL_FILE" "$WHEEL_URL"
    ACTUAL_SHA256=$(openssl dgst -sha256 -r "$WHEEL_FILE")
    if [ "${ACTUAL_SHA256%% *}" != "$WHEEL_SHA256" ]; then
        echo "SHA-256 mismatch for $WHEEL_URL" >&2
        exit 1
    fi

    unzip -p "$WHEEL_FILE" "clang_format/data/bin/$FILENAME" > "$TOOL_FILE"
    chmod +x "$TOOL_FILE"
    mv -f -- "$TOOL_FILE" "$ARTIFACT_DIR/$FILENAME"
}

DownloadClangTool "clang-format"
