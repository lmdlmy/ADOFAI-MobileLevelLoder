# 宿主机单元测试（aarch64 Linux 上直接运行）

验证内联 hook 引擎、sret 调用约定和输入状态机（无需安卓设备）：

```bash
mkdir -p /tmp/tt/android
cp android_log_stub.h /tmp/tt/android/log.h   # 见本目录
g++ -O2 -o /tmp/tt/t1 test.cpp   hooks.cpp hooks_asm.S util.cpp -I/tmp/tt -I. -I../src
g++ -O2 -o /tmp/tt/t2 test2.cpp  hooks.cpp hooks_asm.S util.cpp -I/tmp/tt -I. -I../src
g++ -O2 -o /tmp/tt/t3 test3.cpp  hooks.cpp hooks_asm.S util.cpp -I/tmp/tt -I. -I../src -DINPUT_TEST
/tmp/tt/t1 && /tmp/tt/t2 && /tmp/tt/t3
```

android_log_stub.h 为宿主机提供的 __android_log_vprint 桩。

## 跨版本解析

在 loader 目录运行下面的测试。第二个库使用本机的 3.4.1 arm64 样本，不需要把游戏文件提交到仓库。

```bash
g++ -std=c++17 -ffunction-sections -fdata-sections -Wl,--gc-sections tests/metadata_test.cpp -o /tmp/metadata_test
/tmp/metadata_test
for name in profile compat; do
    g++ -std=c++17 tests/${name}_test.cpp -o /tmp/${name}_test
    /tmp/${name}_test ../gamelibs/libil2cpp.so "$LIBIL2CPP_341"
done
```

metadata_test 使用模拟的重载、错误返回类型、错误地址和静态标志。compat_test 对两个版本检查入口去重、贴图分支的指令序列和调用目标、自动播放启动调用点。还需在真机检查冷启动、触摸、载入含音乐与背景的谱面、重试和返回菜单。
