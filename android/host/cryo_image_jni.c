/* GameActivity's two calls for the game's own executable and libraries: read one from a game archive that is played in
 * place, and prepare one for pe.c (cryo_image.c). A plain folder is read in Java. */
#include "cryo_image.h"
#include "zipmount.h"

#include <jni.h>
#include <stdio.h>
#include <stdlib.h>

static jbyteArray bytes(JNIEnv *env, const uint8_t *data, size_t size)
{
    jbyteArray out = (*env)->NewByteArray(env, (jsize)size);
    if (out) (*env)->SetByteArrayRegion(env, out, 0, (jsize)size, (const jbyte *)data);
    return out;
}

/* NULL: no archive, no such file, or it cannot be read. */
JNIEXPORT jbyteArray JNICALL Java_org_cryostasis_port_GameActivity_nativeArchiveFile(JNIEnv *env, jclass type, jstring name)
{
    (void)type;
    jbyteArray out = NULL;
    const char *path = (*env)->GetStringUTFChars(env, name, NULL);
    zm_mount *mount = path ? zm_from_env("game") : NULL;
    const zm_entry *entry = mount ? zm_find(mount, path) : NULL;
    if (entry && entry->size && entry->size <= (64u << 20)) {
        size_t size = (size_t)entry->size;
        uint8_t *data = malloc(size);
        int ok = 0;
        if (data && (entry->flags & ZM_SIDECAR)) {
            char side[1280];
            FILE *file = zm_sidecar_path(mount, entry, side, sizeof side) ? fopen(side, "rb") : NULL;
            if (file) { ok = fread(data, 1, size, file) == size; fclose(file); }
        } else if (data) {
            ok = zm_pread(mount, entry, data, size, 0) == (long long)size;
        }
        if (ok) out = bytes(env, data, size);
        free(data);
    }
    if (mount) zm_close(mount);
    if (path) (*env)->ReleaseStringUTFChars(env, name, path);
    return out;
}

JNIEXPORT jbyteArray JNICALL Java_org_cryostasis_port_GameActivity_nativePrepareImage(JNIEnv *env, jclass type, jbyteArray file, jint base)
{
    (void)type;
    size_t size = 0;
    const char *why = "out of memory";
    jbyteArray out = NULL;
    jbyte *data = (*env)->GetByteArrayElements(env, file, NULL);
    uint8_t *image = data ? cryo_image_prepare((const uint8_t *)data, (size_t)(*env)->GetArrayLength(env, file), (uint32_t)base, &size, &why) : NULL;
    if (data) (*env)->ReleaseByteArrayElements(env, file, data, JNI_ABORT);
    if (image) out = bytes(env, image, size);
    free(image);
    if (!out && !(*env)->ExceptionCheck(env)) (*env)->ThrowNew(env, (*env)->FindClass(env, "java/io/IOException"), why);
    return out;
}
