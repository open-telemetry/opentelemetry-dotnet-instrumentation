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

    # Pinned wheels from https://pypi.org/project/clang-format/23.1.5/#files.
    case "$OS_TYPE" in
        "linux-glibc")
            # The manylinux_2_27 wheel supports the Ubuntu 18.04 build image's glibc.
            WHEEL_URL=https://files.pythonhosted.org/packages/0e/cc/06adcfb7dfaea4d2c1929202021d4afcdc26915dc75fc0c72d63855da553/clang_format-23.1.5-py2.py3-none-manylinux_2_27_x86_64.manylinux_2_28_x86_64.whl
            WHEEL_SHA256=d97ce49911ba8c89ef3f3c0735a9c7818e4780ab4812c67d1c5fcd829d16ae52
            ;;
        "macos")
            WHEEL_URL=https://files.pythonhosted.org/packages/0a/a9/3a17b3eac861ae4d67dd1bed59672028ac66007da056691553ab6cfa1be5/clang_format-23.1.5-py2.py3-none-macosx_11_0_arm64.whl
            WHEEL_SHA256=3fb740335d939dd02252cd5075050fc8858466b16cf9c1efa2f52da3baa816a7
            ;;
        "windows")
            WHEEL_URL=https://files.pythonhosted.org/packages/7b/67/b91fb3483ca5cdb468fa5e72d836736de5ec29154cc3f58718de6192bc12/clang_format-23.1.5-py2.py3-none-win_amd64.whl
            WHEEL_SHA256=18a4a1a698dd52ed4e288c97d99e93910f8f9d0128b266f65021ecf39c85d034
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
