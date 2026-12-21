//********************************************************************
// scheda Java sample: load a report, feed JSON rows, render and export.
//
// Build & run (requires a JDK, e.g. openjdk-21-jdk):
//   javac scheda/Report.java
//   javac -h . scheda/Report.java          # generates scheda_Report.h
//   cc -shared -fPIC -I<JDK>/include -I<JDK>/include/linux -I../../include \
//      -o libscheda_jni.so scheda_jni.c -L../../build/lib -lscheda \
//      -Wl,-rpath,../../build/lib
//   java -Djava.library.path=. scheda.Report
//
// The native bridge (scheda_jni.c) is a thin JNI wrapper over the C ABI
// (build/lib/libscheda.so); every engine feature is one JNI call away.
//
// NOTE: verified on Ubuntu 24.04 with OpenJDK 21 (pages: 1, ok).
//********************************************************************
package scheda;

public class Report implements AutoCloseable {
    static {
        System.loadLibrary("scheda_jni");
    }

    private long handle;

    // JNI declarations (implemented in scheda_jni.c).
    private static native long openNative();
    private static native void closeNative(long handle);
    private static native int loadXmlNative(long handle, String xml);
    private static native int addDatasourceModelNative(long handle, String name,
                                                       String[] columns,
                                                       int[] types);
    private static native int addRowJsonNative(long handle, String name,
                                               String json);
    private static native int renderNative(long handle);
    private static native int pageCountNative(long handle);
    private static native String previewHtmlNative(long handle);
    private static native int exportPdfNative(long handle, String path);
    private static native String lastErrorNative(long handle);

    public Report() {
        handle = openNative();
        if (handle == 0)
            throw new IllegalStateException("sc_report_open failed");
    }

    public void close() { closeNative(handle); handle = 0; }

    public void loadXml(String xml) {
        if (loadXmlNative(handle, xml) != 0)
            throw new IllegalStateException("load failed: " + lastError());
    }

    public void addDatasourceModel(String name, String[] columns,
                                   int[] types) {
        if (addDatasourceModelNative(handle, name, columns, types) != 0)
            throw new IllegalStateException("datasource failed: " +
                                            lastError());
    }

    public void addRowJson(String name, String json) {
        if (addRowJsonNative(handle, name, json) < 0)
            throw new IllegalStateException("add row failed: " + lastError());
    }

    public void render() {
        if (renderNative(handle) != 0)
            throw new IllegalStateException("render failed: " + lastError());
    }

    public int pageCount() { return pageCountNative(handle); }

    public String previewHtml() { return previewHtmlNative(handle); }

    public void exportPdf(String path) {
        if (exportPdfNative(handle, path) != 0)
            throw new IllegalStateException("export failed: " + lastError());
    }

    public String lastError() { return lastErrorNative(handle); }

    public static void main(String[] args) throws Exception {
        String xml = """
            <?xml version="1.0" encoding="UTF-8"?>
            <Report name="JavaSample">
              <Page width="595" height="842" marginLeft="40" marginTop="40" marginRight="40" marginBottom="40"
                    watermarkText="JAVA" watermarkFontSize="40" watermarkAngle="-40"
                    watermarkOpacity="15" watermarkTile="true">
                <ReportHeader geometry="0,0,515,44">
                  <Text geometry="0,4,515,30" content="Scheda from Java" fontSize="20" bold="true" align="Center"/>
                </ReportHeader>
                <Data datasource="rows" geometry="0,0,515,26">
                  <Text geometry="0,3,300,20" content="$D{name}" fontSize="12"/>
                  <Text geometry="310,3,90,20" content="$D{qty}" fontSize="12" align="Right"/>
                  <Text geometry="410,3,105,20" content="$D{price}" fontSize="12" align="Right"/>
                </Data>
              </Page>
            </Report>
            """;

        try (Report report = new Report()) {
            report.loadXml(xml);
            report.addDatasourceModel("rows",
                                      new String[] {"name", "qty", "price"},
                                      new int[] {0, 1, 1}); // string, num, num
            report.addRowJson("rows",
                              "{\"name\":\"Alice\",\"qty\":3,\"price\":19.90}");
            report.addRowJson("rows",
                              "{\"name\":\"Bob\",\"qty\":1,\"price\":45.00}");
            report.addRowJson("rows",
                              "{\"name\":\"Carol\",\"qty\":7,\"price\":8.25}");

            report.render();
            System.out.println("pages: " + report.pageCount());

            java.nio.file.Files.writeString(
                java.nio.file.Path.of("java_report.html"),
                report.previewHtml());
            System.out.println("preview html: java_report.html");

            report.exportPdf("java_report.pdf");
            System.out.println("pdf: java_report.pdf ("
                + java.nio.file.Files.size(
                      java.nio.file.Path.of("java_report.pdf"))
                + " bytes)");
        }
        System.out.println("java sample: ok");
    }
}
