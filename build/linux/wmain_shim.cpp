// 本文件为 BackendMathLibrary 自写代码（非 Microsoft/calculator 源码）。
// wmain_shim.cpp — 让以 int wmain() 为入口的测试在 Linux 上也能链接。
//
// MSVC 把 wmain 当作入口点，GCC 只认 main。本库的测试都用无参 wmain，
// 这里补一个 main 转发过去即可（不转发命令行参数）。

int wmain();

int main()
{
    return wmain();
}
