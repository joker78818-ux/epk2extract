package org.openlgtv.epk2extract

import android.content.Context
import java.io.File

/**
 * Installs the bundled TV key database (the .pem files plus
 * AES.key/MTK.key from the keys assets folder) into internal
 * storage, where the native engine can read it as plain files.
 * Reinstalls when the app version changes.
 */
object KeysInstaller {

    fun keysDir(context: Context): File = File(context.filesDir, "keys")

    /** Ensures the key database is installed; returns the file count. */
    fun ensureInstalled(context: Context): Int {
        val dir = keysDir(context)
        val version = appVersion(context)
        val marker = File(dir, ".installed-version")
        val installedCount =
            dir.listFiles()?.count { it.isFile && !it.name.startsWith(".") } ?: 0
        val markerVersion =
            runCatching { if (marker.canRead()) marker.readText().trim() else null }
                .getOrNull()

        if (dir.isDirectory && installedCount > 0 && markerVersion == version) {
            return installedCount
        }

        dir.deleteRecursively()
        dir.mkdirs()
        var count = 0
        for (name in context.assets.list("keys").orEmpty()) {
            val out = File(dir, name)
            context.assets.open("keys/$name").use { input ->
                out.outputStream().use { output -> input.copyTo(output) }
            }
            count++
        }
        runCatching { marker.writeText(version) }
        return count
    }

    private fun appVersion(context: Context): String =
        runCatching {
            context.packageManager.getPackageInfo(context.packageName, 0).versionName
        }.getOrNull() ?: "?"
}
