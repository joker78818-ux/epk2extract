package org.openlgtv.epk2extract

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.OpenableColumns
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.compose.BackHandler
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.border
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.dynamicDarkColorScheme
import androidx.compose.material3.dynamicLightColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.core.content.FileProvider
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import java.util.Locale

/** Directory all extractions write into (app-specific external storage). */
private fun outputDir(context: Context): File {
    val base = context.getExternalFilesDir(null) ?: context.filesDir
    return File(base, "EPK2Extract").apply { mkdirs() }
}

private fun formatSize(bytes: Long): String {
    if (bytes < 0) return "unknown size"
    return when {
        bytes < 1024 -> "$bytes B"
        bytes < 1024 * 1024 -> String.format(Locale.US, "%.1f KiB", bytes / 1024.0)
        bytes < 1024L * 1024 * 1024 ->
            String.format(Locale.US, "%.1f MiB", bytes / (1024.0 * 1024))
        else -> String.format(Locale.US, "%.2f GiB", bytes / (1024.0 * 1024 * 1024))
    }
}

private fun countFiles(dir: File): Int =
    if (dir.isDirectory) dir.walkTopDown().count { it.isFile } else 0

/** One file found in the output folder, for the in-app browser. */
private data class OutputEntry(
    val relativePath: String,
    val file: File,
    val size: Long
)

/** Lists extracted files under [root] (capped, sorted by path). */
private fun collectOutputEntries(root: File, cap: Int = 5000): List<OutputEntry> {
    if (!root.isDirectory) return emptyList()
    val result = mutableListOf<OutputEntry>()
    val iterator = root.walkTopDown().iterator()
    while (iterator.hasNext() && result.size < cap) {
        val f = iterator.next()
        if (f.isFile) {
            result.add(OutputEntry(f.relativeTo(root).path, f, f.length()))
        }
    }
    return result.sortedBy { it.relativePath }
}

private fun queryDisplayInfo(context: Context, uri: Uri): Pair<String, Long> {
    var name = "input.bin"
    var size = -1L
    context.contentResolver.query(
        uri, arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE),
        null, null, null
    )?.use { cursor ->
        if (cursor.moveToFirst()) {
            val nameIndex = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
            val sizeIndex = cursor.getColumnIndex(OpenableColumns.SIZE)
            if (nameIndex >= 0 && !cursor.isNull(nameIndex)) {
                cursor.getString(nameIndex)?.let { name = it }
            }
            if (sizeIndex >= 0 && !cursor.isNull(sizeIndex)) {
                size = cursor.getLong(sizeIndex)
            }
        }
    }
    return name to size
}

/**
 * Copies a picked content:// file into app cache storage so the native
 * engine can mmap it by path. Returns the local file, or null on error.
 * (An empty picked file still returns a 0-byte file so the engine can
 * report it gracefully in the log.)
 */
private fun copyUriToCache(context: Context, uri: Uri, displayName: String): File? {
    val safeName = displayName.substringAfterLast('/')
        .replace(Regex("[^A-Za-z0-9._-]"), "_")
        .ifBlank { "input.bin" }
    val dir = File(context.cacheDir, "input").apply { mkdirs() }
    val dest = File(dir, safeName)
    if (dest.exists()) dest.delete()
    val input = context.contentResolver.openInputStream(uri) ?: return null
    input.use { ins -> dest.outputStream().use { outs -> ins.copyTo(outs) } }
    return if (dest.exists()) dest else null
}

class MainActivity : ComponentActivity() {

    private val incomingUri = mutableStateOf<Uri?>(null)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        incomingUri.value = viewUriFrom(intent)
        setContent {
            EpkTheme {
                Epk2ExtractApp(incomingUri)
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        incomingUri.value = viewUriFrom(intent)
    }

    private fun viewUriFrom(intent: Intent?): Uri? =
        if (intent?.action == Intent.ACTION_VIEW) intent.data else null
}

@Composable
private fun EpkTheme(content: @Composable () -> Unit) {
    val context = LocalContext.current
    val dark = isSystemInDarkTheme()
    val scheme = when {
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && dark ->
            dynamicDarkColorScheme(context)
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.S ->
            dynamicLightColorScheme(context)
        dark -> darkColorScheme()
        else -> lightColorScheme()
    }
    MaterialTheme(colorScheme = scheme, content = content)
}

@OptIn(androidx.compose.material3.ExperimentalMaterial3Api::class)
@Composable
private fun Epk2ExtractApp(incomingUri: MutableState<Uri?>) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val clipboard = LocalClipboardManager.current

    var selectedName by remember { mutableStateOf<String?>(null) }
    var selectedSize by remember { mutableLongStateOf(-1L) }
    var inputFile by remember { mutableStateOf<File?>(null) }
    var isCopying by remember { mutableStateOf(false) }
    var isRunning by remember { mutableStateOf(false) }
    var sigCheck by remember { mutableStateOf(false) }
    var sigOnly by remember { mutableStateOf(false) }
    var noUnsquash by remember { mutableStateOf(false) }
    var resultCode by remember { mutableStateOf<Int?>(null) }
    var outputCount by remember { mutableIntStateOf(-1) }
    var keysCount by remember { mutableIntStateOf(-1) }

    val logs = remember { mutableStateListOf<String>() }
    val logListState = rememberLazyListState()
    val outDir = remember { outputDir(context) }

    // In-app output browser state.
    var showBrowser by remember { mutableStateOf(false) }
    var browserEntries by remember { mutableStateOf<List<OutputEntry>>(emptyList()) }
    var browserLoading by remember { mutableStateOf(false) }
    var selectedEntry by remember { mutableStateOf<OutputEntry?>(null) }

    fun refreshBrowser() {
        scope.launch {
            browserLoading = true
            browserEntries = withContext(Dispatchers.IO) { collectOutputEntries(outDir) }
            browserLoading = false
        }
    }

    LaunchedEffect(showBrowser) {
        if (showBrowser) refreshBrowser()
    }

    BackHandler(enabled = showBrowser) { showBrowser = false }

    fun toast(message: String) {
        Toast.makeText(context, message, Toast.LENGTH_SHORT).show()
    }

    fun appendLog(line: String) {
        logs.add(line)
        if (logs.size > 4000) {
            logs.removeRange(0, logs.size - 4000)
        }
    }

    fun pickInput(uri: Uri) {
        if (isRunning || isCopying) return
        scope.launch {
            isCopying = true
            val (displayName, displaySize) =
                withContext(Dispatchers.IO) { queryDisplayInfo(context, uri) }
            val copied = withContext(Dispatchers.IO) {
                copyUriToCache(context, uri, displayName)
            }
            isCopying = false
            if (copied == null) {
                toast("Could not read the selected file")
                return@launch
            }
            inputFile = copied
            selectedName = displayName
            selectedSize = if (displaySize >= 0) displaySize else copied.length()
            resultCode = null
            outputCount = -1
            toast("Ready to extract: $displayName")
        }
    }

    val filePicker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) pickInput(uri)
    }

    // Copies a browsed output file to a user-chosen destination (SAF).
    val exportLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.CreateDocument("application/octet-stream")
    ) { uri ->
        val entry = selectedEntry
        if (uri != null && entry != null) {
            scope.launch {
                val ok = withContext(Dispatchers.IO) {
                    runCatching {
                        context.contentResolver.openOutputStream(uri)?.use { out ->
                            entry.file.inputStream().use { it.copyTo(out) }
                        } ?: error("no output stream")
                    }.isSuccess
                }
                toast(if (ok) "Exported ${entry.file.name}" else "Export failed")
            }
        }
        selectedEntry = null
    }

    fun shareEntry(entry: OutputEntry) {
        val uri = FileProvider.getUriForFile(
            context, "org.openlgtv.epk2extract.fileprovider", entry.file
        )
        val intent = Intent(Intent.ACTION_SEND).apply {
            type = "application/octet-stream"
            putExtra(Intent.EXTRA_STREAM, uri)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
        context.startActivity(Intent.createChooser(intent, "Share ${entry.file.name}"))
    }

    // "Open with" VIEW intents and key-database installation.
    LaunchedEffect(incomingUri.value) {
        val uri = incomingUri.value ?: return@LaunchedEffect
        incomingUri.value = null
        pickInput(uri)
    }
    LaunchedEffect(Unit) {
        keysCount = withContext(Dispatchers.IO) { KeysInstaller.ensureInstalled(context) }
    }
    LaunchedEffect(logs.size) {
        if (logs.isNotEmpty()) logListState.scrollToItem(logs.size - 1)
    }

    fun startExtraction() {
        val input = inputFile ?: return
        if (isRunning || isCopying) return
        logs.clear()
        resultCode = null
        outputCount = -1
        isRunning = true

        var flags = 0
        if (sigCheck) flags = flags or NativeBridge.FLAG_SIG_CHECK
        if (sigOnly) flags = flags or NativeBridge.FLAG_SIG_ONLY
        if (noUnsquash) flags = flags or NativeBridge.FLAG_NO_UNSQUASH

        val keysDir = KeysInstaller.keysDir(context)
        val sink = object : NativeBridge.LogSink {
            override fun onLog(line: String) {
                scope.launch(Dispatchers.Main) { appendLog(line) }
            }
        }
        scope.launch {
            val rc = withContext(Dispatchers.IO) {
                NativeBridge.runExtraction(
                    input.absolutePath, outDir.absolutePath,
                    keysDir.absolutePath, flags, sink
                )
            }
            isRunning = false
            resultCode = rc
            outputCount = withContext(Dispatchers.IO) { countFiles(outDir) }
            when (rc) {
                NativeBridge.RESULT_OK -> toast("Extraction complete")
                NativeBridge.RESULT_CANCELLED -> toast("Extraction cancelled")
                NativeBridge.RESULT_CRASHED -> toast("Extractor crashed — app is fine")
                else -> toast("Extraction failed — see the log")
            }
        }
    }

    Scaffold(
        topBar = {
            TopAppBar(
                title = {
                    Column {
                        Text("EPK2Extract", style = MaterialTheme.typography.titleLarge)
                        Text(
                            "TV firmware extractor",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                }
            )
        }
    ) { padding ->
        if (showBrowser) {
            BrowserContent(
                padding = padding,
                entries = browserEntries,
                loading = browserLoading,
                onBack = { showBrowser = false },
                onRefresh = { refreshBrowser() },
                onEntryClick = { selectedEntry = it }
            )
        } else {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(padding)
                .verticalScroll(rememberScrollState())
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            // ---- Firmware file -------------------------------------------------
            Card(Modifier.fillMaxWidth()) {
                Column(
                    Modifier.padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Text("Firmware file", style = MaterialTheme.typography.titleMedium)
                    if (selectedName == null) {
                        Text(
                            "No file selected yet. Pick a firmware image — the format is detected automatically.",
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    } else {
                        Text(
                            selectedName!!,
                            style = MaterialTheme.typography.bodyLarge,
                            fontWeight = FontWeight.SemiBold,
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis
                        )
                        Text(
                            formatSize(selectedSize),
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                    if (isCopying) {
                        LinearProgressIndicator(Modifier.fillMaxWidth())
                        Text(
                            "Copying file to app storage…",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Button(
                            onClick = { filePicker.launch(arrayOf("*/*")) },
                            enabled = !isRunning && !isCopying
                        ) {
                            Text(if (selectedName == null) "Choose file…" else "Change file…")
                        }
                        if (selectedName != null) {
                            TextButton(
                                onClick = {
                                    selectedName = null
                                    inputFile = null
                                    selectedSize = -1L
                                    resultCode = null
                                },
                                enabled = !isRunning && !isCopying
                            ) { Text("Clear") }
                        }
                    }
                }
            }

            // ---- Options -------------------------------------------------------
            Card(Modifier.fillMaxWidth()) {
                Column(
                    Modifier.padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    Text("Options", style = MaterialTheme.typography.titleMedium)

                    OptionRow(
                        title = "Verify digital signatures",
                        description = "Check EPK2/EPK3 RSA signatures against the bundled keys (-s).",
                        checked = sigCheck,
                        onCheckedChange = { value ->
                            sigCheck = value
                            if (!value) sigOnly = false
                        }
                    )
                    OptionRow(
                        title = "Signature check only",
                        description = "Only verify the signature; do not extract (-S).",
                        checked = sigOnly,
                        onCheckedChange = { sigOnly = it },
                        enabled = sigCheck
                    )
                    OptionRow(
                        title = "Don't auto-extract SquashFS",
                        description = "Leave .squashfs filesystem images untouched (-n).",
                        checked = noUnsquash,
                        onCheckedChange = { noUnsquash = it }
                    )
                }
            }

            // ---- Output --------------------------------------------------------
            Card(Modifier.fillMaxWidth()) {
                Column(
                    Modifier.padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    Text("Output", style = MaterialTheme.typography.titleMedium)
                    Text(
                        outDir.absolutePath,
                        style = MaterialTheme.typography.bodySmall,
                        fontFamily = FontFamily.Monospace,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    Text(
                        if (keysCount >= 0) {
                            "Key database: $keysCount bundled key files ready."
                        } else {
                            "Preparing bundled key database…"
                        },
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    if (outputCount >= 0) {
                        Text(
                            "Extracted files on disk: $outputCount",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        TextButton(
                            onClick = { showBrowser = true },
                            enabled = !isRunning
                        ) { Text("Browse extracted files") }
                        TextButton(
                            onClick = {
                                if (isRunning) return@TextButton
                                scope.launch {
                                    withContext(Dispatchers.IO) {
                                        outDir.deleteRecursively()
                                        outDir.mkdirs()
                                    }
                                    outputCount = 0
                                    toast("Output folder cleared")
                                }
                            },
                            enabled = !isRunning
                        ) { Text("Clear output folder") }
                    }
                }
            }

            // ---- Run controls --------------------------------------------------
            if (isRunning) {
                LinearProgressIndicator(Modifier.fillMaxWidth())
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        "Extracting…",
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    OutlinedButton(
                        onClick = {
                            NativeBridge.cancelExtraction()
                            toast("Cancelling…")
                        }
                    ) { Text("Cancel") }
                }
            } else {
                Button(
                    onClick = { startExtraction() },
                    enabled = inputFile != null && !isCopying,
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(54.dp)
                ) {
                    Text("Extract firmware", style = MaterialTheme.typography.titleMedium)
                }
            }

            // ---- Result banner --------------------------------------------------
            AnimatedVisibility(visible = resultCode != null && !isRunning) {
                val rc = resultCode
                val scheme = MaterialTheme.colorScheme
                val (container, content, message) = when (rc) {
                    NativeBridge.RESULT_OK -> Triple(
                        scheme.primaryContainer, scheme.onPrimaryContainer,
                        "Extraction complete" +
                            (if (outputCount >= 0) " — $outputCount file(s) written." else ".")
                    )
                    NativeBridge.RESULT_CANCELLED -> Triple(
                        scheme.tertiaryContainer, scheme.onTertiaryContainer,
                        "Extraction cancelled by user."
                    )
                    NativeBridge.RESULT_CRASHED -> Triple(
                        scheme.errorContainer, scheme.onErrorContainer,
                        "The extractor crashed on this file. The app itself was not affected — this file is likely corrupt or unsupported."
                    )
                    NativeBridge.RESULT_INTERNAL -> Triple(
                        scheme.errorContainer, scheme.onErrorContainer,
                        "Internal error starting the extractor."
                    )
                    else -> Triple(
                        scheme.errorContainer, scheme.onErrorContainer,
                        "Extraction failed. See the log below for the reason (unsupported or corrupt file, or missing decryption keys for this TV model)."
                    )
                }
                Box(
                    Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(12.dp))
                        .background(container)
                        .padding(16.dp)
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Box(
                            Modifier
                                .size(10.dp)
                                .clip(CircleShape)
                                .background(content)
                        )
                        Spacer(Modifier.size(12.dp))
                        Text(message, color = content, style = MaterialTheme.typography.bodyMedium)
                    }
                }
            }

            // ---- Log console ---------------------------------------------------
            Card(
                Modifier.fillMaxWidth(),
                colors = CardDefaults.cardColors(
                    containerColor = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.35f)
                )
            ) {
                Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Row(
                        Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text("Log", style = MaterialTheme.typography.titleMedium)
                        Row {
                            TextButton(
                                onClick = {
                                    clipboard.setText(AnnotatedString(logs.joinToString("\n")))
                                    toast("Log copied to clipboard")
                                },
                                enabled = logs.isNotEmpty()
                            ) { Text("Copy") }
                            TextButton(
                                onClick = { logs.clear() },
                                enabled = logs.isNotEmpty() && !isRunning
                            ) { Text("Clear") }
                        }
                    }
                    HorizontalDivider()
                    Box(
                        Modifier
                            .fillMaxWidth()
                            .height(300.dp)
                            .border(
                                1.dp,
                                MaterialTheme.colorScheme.outline.copy(alpha = 0.5f),
                                RoundedCornerShape(8.dp)
                            )
                    ) {
                        if (logs.isEmpty()) {
                            Text(
                                if (isRunning) "Waiting for extractor output…"
                                else "Extraction output will appear here.",
                                modifier = Modifier.padding(12.dp),
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                        } else {
                            LazyColumn(
                                state = logListState,
                                modifier = Modifier
                                    .fillMaxSize()
                                    .padding(8.dp)
                            ) {
                                items(logs.size) { index ->
                                    Text(
                                        logs[index],
                                        fontFamily = FontFamily.Monospace,
                                        fontSize = 12.sp,
                                        lineHeight = 16.sp,
                                        color = MaterialTheme.colorScheme.onSurface
                                    )
                                }
                            }
                        }
                    }
                }
            }

            // ---- Help / about --------------------------------------------------
            Card(Modifier.fillMaxWidth()) {
                Column(
                    Modifier.padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Text("Supported formats", style = MaterialTheme.typography.titleMedium)
                    Text(
                        "LG EPK v1/v2/v3, MTK pkg/upg (incl. Philips fusion), Realtek, " +
                            "SquashFS, Cramfs, JFFS2, uImage, gzip, LZ4/LZO/LZHS, " +
                            "PVR recordings (.str/.pif) and SYM symbol files. Nested " +
                            "archives are extracted recursively.",
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    HorizontalDivider()
                    Text(
                        "EPK2/EPK3 firmware is encrypted with per-model AES keys. " +
                            "If extraction reports it cannot decrypt the header, the key " +
                            "for your TV model is not bundled — keys can be dumped from " +
                            "the TV itself (see the upstream epk2extract README). " +
                            "Signature verification (-s) uses the same bundled PEM keys.",
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    HorizontalDivider()
                    Text(
                        "Open source (GPL-2.0) • Native engine: epk2extract by the " +
                            "openlgtv community. Extraction runs in an isolated child " +
                            "process, so a bad file can never crash the app.",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
        }
        }

        selectedEntry?.let { entry ->
            AlertDialog(
                onDismissRequest = { selectedEntry = null },
                title = {
                    Text(
                        entry.file.name,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis
                    )
                },
                text = {
                    Text("${entry.relativePath}\n${formatSize(entry.size)}")
                },
                confirmButton = {
                    TextButton(onClick = { exportLauncher.launch(entry.file.name) }) {
                        Text("Export")
                    }
                },
                dismissButton = {
                    Row {
                        TextButton(
                            onClick = {
                                shareEntry(entry)
                                selectedEntry = null
                            }
                        ) { Text("Share") }
                        TextButton(onClick = { selectedEntry = null }) { Text("Close") }
                    }
                }
            )
        }
    }
}

@Composable
private fun BrowserContent(
    padding: PaddingValues,
    entries: List<OutputEntry>,
    loading: Boolean,
    onBack: () -> Unit,
    onRefresh: () -> Unit,
    onEntryClick: (OutputEntry) -> Unit
) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .padding(padding)
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            TextButton(onClick = onBack) { Text("Back") }
            Text("Extracted files", style = MaterialTheme.typography.titleMedium)
            TextButton(onClick = onRefresh, enabled = !loading) { Text("Refresh") }
        }
        if (loading) {
            LinearProgressIndicator(Modifier.fillMaxWidth())
            Text(
                "Scanning output folder…",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        } else if (entries.isEmpty()) {
            Text(
                "No extracted files yet. Run an extraction first — files will appear here.",
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        } else {
            Text(
                "${entries.size} file(s) — tap one to export or share it.",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            LazyColumn(
                modifier = Modifier
                    .fillMaxWidth()
                    .weight(1f),
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                items(entries.size) { index ->
                    val entry = entries[index]
                    Card(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable { onEntryClick(entry) }
                    ) {
                        Column(Modifier.padding(12.dp)) {
                            Text(
                                entry.relativePath,
                                style = MaterialTheme.typography.bodyMedium,
                                maxLines = 2,
                                overflow = TextOverflow.Ellipsis
                            )
                            Text(
                                formatSize(entry.size),
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun OptionRow(
    title: String,
    description: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    enabled: Boolean = true
) {
    Row(
        Modifier
            .fillMaxWidth()
            .padding(vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(Modifier.weight(1f)) {
            Text(
                title,
                style = MaterialTheme.typography.bodyLarge,
                color = if (enabled) MaterialTheme.colorScheme.onSurface
                else MaterialTheme.colorScheme.onSurface.copy(alpha = 0.4f)
            )
            Text(
                description,
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
        Switch(
            checked = checked,
            onCheckedChange = onCheckedChange,
            enabled = enabled
        )
    }
}
