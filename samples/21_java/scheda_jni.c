//********************************************************************
// scheda Java sample: thin JNI bridge over the scheda C ABI.
//
// Generates scheda_Report.h via:  javac -h . scheda/Report.java
// Compiles (Linux):  cc -shared -fPIC -I<JDK>/include -I<JDK>/include/linux \
//                      -I../../include -o libscheda_jni.so scheda_jni.c \
//                      -L../../build/lib -lscheda -Wl,-rpath,../../build/lib
//
// NOTE: verified on Ubuntu 24.04 with OpenJDK 21 (pages: 1, ok).
//********************************************************************
#include "scheda_Report.h"

#include "scheda.h"

#include <stdlib.h>
#include <string.h>

static void *ptr(jlong h) { return (void *)(intptr_t)h; }

static jstring to_java(JNIEnv *env, const char *utf8)
{
    return utf8 != NULL ? (*env)->NewStringUTF(env, utf8) : NULL;
}

static const char *from_java(JNIEnv *env, jstring s, char *buf, size_t cap)
{
    if (s == NULL)
        return "";
    const char *p = (*env)->GetStringUTFChars(env, s, NULL);
    if (p == NULL)
        return "";
    strncpy(buf, p, cap - 1);
    buf[cap - 1] = '\0';
    (*env)->ReleaseStringUTFChars(env, s, p);
    return buf;
}

#define MAXBUF 4096

JNIEXPORT jlong JNICALL Java_scheda_Report_openNative(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    return (jlong)(intptr_t)sc_report_open();
}

JNIEXPORT void JNICALL Java_scheda_Report_closeNative(JNIEnv *env, jclass cls,
                                                      jlong handle)
{
    (void)env;
    (void)cls;
    if (handle != 0)
        sc_report_close((sc_report_t)ptr(handle));
}

JNIEXPORT jint JNICALL Java_scheda_Report_loadXmlNative(JNIEnv *env, jclass cls,
                                                        jlong handle,
                                                        jstring xml)
{
    (void)cls;
    if (handle == 0)
        return SC_ERR_INVALID_ARG;
    const char *p = (*env)->GetStringUTFChars(env, xml, NULL);
    if (p == NULL)
        return SC_ERR_INVALID_ARG;
    const int rc = sc_report_load_string((sc_report_t)ptr(handle), p,
                                         strlen(p));
    (*env)->ReleaseStringUTFChars(env, xml, p);
    return rc;
}

JNIEXPORT jint JNICALL Java_scheda_Report_addDatasourceModelNative(
    JNIEnv *env, jclass cls, jlong handle, jstring name, jobjectArray columns,
    jintArray types)
{
    (void)cls;
    if (handle == 0 || columns == NULL || types == NULL)
        return SC_ERR_INVALID_ARG;

    char namebuf[MAXBUF];
    from_java(env, name, namebuf, sizeof(namebuf));

    const jsize n = (*env)->GetArrayLength(env, columns);
    if ((*env)->GetArrayLength(env, types) != n)
        return SC_ERR_INVALID_ARG; // column/type arrays must match
    jint *type_elems = (*env)->GetIntArrayElements(env, types, NULL);
    if (type_elems == NULL)
        return SC_ERR_INVALID_ARG;

    sc_datasource_column_t *cols =
        (sc_datasource_column_t *)malloc(sizeof(*cols) * (size_t)n);
    char **colbufs = (char **)malloc(sizeof(char *) * (size_t)n);
    if (cols == NULL || colbufs == NULL)
    {
        free(cols);
        free(colbufs);
        (*env)->ReleaseIntArrayElements(env, types, type_elems, JNI_ABORT);
        return SC_ERR_NOMEM;
    }
    for (jsize i = 0; i < n; ++i)
    {
        colbufs[i] = (char *)malloc(MAXBUF);
        if (colbufs[i] == NULL)
        {
            for (jsize j = 0; j < i; ++j)
                free(colbufs[j]);
            free(colbufs);
            free(cols);
            (*env)->ReleaseIntArrayElements(env, types, type_elems, JNI_ABORT);
            return SC_ERR_NOMEM;
        }
        jstring cname = (jstring)(*env)->GetObjectArrayElement(env, columns, i);
        from_java(env, cname, colbufs[i], MAXBUF);
        cols[i].name = colbufs[i];
        cols[i].type = type_elems[i];
    }
    (*env)->ReleaseIntArrayElements(env, types, type_elems, JNI_ABORT);

    const int rc = sc_report_add_datasource_model(
        (sc_report_t)ptr(handle), namebuf, cols, (int)n);

    for (jsize i = 0; i < n; ++i)
        free(colbufs[i]);
    free(colbufs);
    free(cols);
    return rc;
}

JNIEXPORT jint JNICALL Java_scheda_Report_addRowJsonNative(JNIEnv *env,
                                                           jclass cls,
                                                           jlong handle,
                                                           jstring name,
                                                           jstring json)
{
    (void)cls;
    if (handle == 0)
        return SC_ERR_INVALID_ARG;
    char namebuf[MAXBUF];
    const char *nb = from_java(env, name, namebuf, sizeof(namebuf));
    const char *jb = (*env)->GetStringUTFChars(env, json, NULL);
    if (jb == NULL)
        return SC_ERR_INVALID_ARG;
    const int rc = sc_datasource_model_add_row_json(
        (sc_report_t)ptr(handle), nb, jb, strlen(jb));
    (*env)->ReleaseStringUTFChars(env, json, jb);
    return rc;
}

JNIEXPORT jint JNICALL Java_scheda_Report_renderNative(JNIEnv *env, jclass cls,
                                                       jlong handle)
{
    (void)env;
    (void)cls;
    return handle == 0 ? SC_ERR_INVALID_ARG
                       : sc_report_render((sc_report_t)ptr(handle));
}

JNIEXPORT jint JNICALL Java_scheda_Report_pageCountNative(JNIEnv *env,
                                                          jclass cls,
                                                          jlong handle)
{
    (void)env;
    (void)cls;
    return handle == 0 ? 0 : sc_report_page_count((sc_report_t)ptr(handle));
}

JNIEXPORT jstring JNICALL Java_scheda_Report_previewHtmlNative(JNIEnv *env,
                                                               jclass cls,
                                                               jlong handle)
{
    (void)cls;
    if (handle == 0)
        return NULL;
    return to_java(env, sc_report_render_preview_html_string(
                           (sc_report_t)ptr(handle)));
}

JNIEXPORT jint JNICALL Java_scheda_Report_exportPdfNative(JNIEnv *env,
                                                          jclass cls,
                                                          jlong handle,
                                                          jstring path)
{
    (void)cls;
    if (handle == 0)
        return SC_ERR_INVALID_ARG;
    char pathbuf[MAXBUF];
    const char *pb = from_java(env, path, pathbuf, sizeof(pathbuf));
    return sc_report_export_pdf((sc_report_t)ptr(handle), pb);
}

JNIEXPORT jstring JNICALL Java_scheda_Report_lastErrorNative(JNIEnv *env,
                                                             jclass cls,
                                                             jlong handle)
{
    (void)cls;
    if (handle == 0)
        return NULL;
    return to_java(env, sc_report_last_error((sc_report_t)ptr(handle)));
}
