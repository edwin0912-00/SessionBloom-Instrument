#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
delivery="$PWD"
task_user_root="$HOME"
stamp=$(date +%Y%m%d-%H%M%S)
backup="$task_user_root/Library/Application Support/SessionBloom/Backups/$stamp"
install_copy() {
    local source="$1" target="$2"
    [[ -e "$source" ]] || { echo "Missing delivery file: $source"; exit 1; }
    mkdir -p "$(dirname "$target")"
    if [[ -e "$target" ]]; then
        mkdir -p "$backup"
        mv "$target" "$backup/$(basename "$target")"
    fi
    ditto "$source" "$target"
}
for needed in Content/presets.json SessionBloom.vst3/Contents/MacOS/SessionBloom SessionBloom.component/Contents/MacOS/SessionBloom SessionBloom.app/Contents/MacOS/SessionBloom; do
    [[ -f "$delivery/$needed" ]] || { echo "Incomplete package: $needed"; exit 1; }
done
codesign --verify --deep --strict "$delivery/SessionBloom.vst3"
codesign --verify --deep --strict "$delivery/SessionBloom.component"
codesign --verify --deep --strict "$delivery/SessionBloom.app"
install_copy "$delivery/Content" "$task_user_root/Library/Application Support/SessionBloom/Content"
install_copy "$delivery/SessionBloom.vst3" "$task_user_root/Library/Audio/Plug-Ins/VST3/SessionBloom.vst3"
install_copy "$delivery/SessionBloom.component" "$task_user_root/Library/Audio/Plug-Ins/Components/SessionBloom.component"
install_copy "$delivery/SessionBloom.app" "$task_user_root/Applications/SessionBloom.app"
echo "Installed SessionBloom. Existing copies, if any, are preserved in: $backup"
open "$task_user_root/Applications/SessionBloom.app"
