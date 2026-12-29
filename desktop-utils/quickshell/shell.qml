//@ pragma UseQApplication

import Quickshell

// Quickshell 顶栏入口：为所有已连接显示器创建独立悬浮状态栏
ShellRoot {
    Variants {
        model: Quickshell.screens

        Bar {
            required property var modelData
            screen: modelData
        }
    }
}
