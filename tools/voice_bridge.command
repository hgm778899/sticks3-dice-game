#!/bin/zsh
# 双击启动语音桥（macOS）：设备上的语音会转写成文字并复制到剪贴板
cd "$(dirname "$0")/.."
python3 tools/voice_bridge.py "$@"
