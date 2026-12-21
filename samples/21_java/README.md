# Java 样例（JNI）

`scheda/scheda_jni.c` 是一个薄 JNI 桥（每个引擎能力对应一个 native 方法），
`scheda/Report.java` 在其上封装成 `AutoCloseable` 的资源类，支持 try-with-resources。

## 运行（需 JDK）

```bash
# 1. 构建引擎共享库（build/lib/libscheda.so）
cd scheda && cmake -S . -B build && cmake --build build -j --target scheda_shared

# 2. 编译 Java + 生成 JNI 头 + 编译 JNI 桥
cd samples/21_java
javac scheda/Report.java
javac -h . scheda/Report.java          # 生成 scheda_Report.h
cc -shared -fPIC -I<JDK>/include -I<JDK>/include/linux -I../../include \
   -o libscheda_jni.so scheda_jni.c -L../../build/lib -lscheda \
   -Wl,-rpath,../../build/lib

# 3. 运行
java -Djava.library.path=. scheda.Report
```

输出：`java_report.html`（预览 HTML）+ `java_report.pdf`，并打印页数与 PDF 大小。

## 要点

- `Report` 实现 `AutoCloseable`，`try (Report report = new Report()) { ... }` 自动关闭句柄；
- 列 schema 用 `String[] columns + int[] types`（类型即 C ABI 的 `SC_COL_*` 枚举值：
  string=0、number=1…，见 `scheda.h`）；
- `addRowJson` 在返回 `< 0` 时抛异常（0 起始行号是成功）；
- 所有失败路径都会把 `sc_report_last_error` 的文案带进 `IllegalStateException`。

验证状态：✅ Ubuntu 24.04 + OpenJDK 21（openjdk-21-jdk）实测通过，输出
`java_report.html`（含 Alice/Bob/Carol 三行数据与价格列）+ `java_report.pdf`（1 页）。
