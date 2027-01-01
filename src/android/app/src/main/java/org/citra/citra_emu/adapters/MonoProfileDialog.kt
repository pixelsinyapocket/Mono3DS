// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
package org.citra.citra_emu.adapters

import android.app.Dialog
import android.graphics.Typeface
import android.net.Uri
import android.os.Bundle
import android.widget.*
import androidx.activity.result.contract.ActivityResultContracts
import androidx.fragment.app.DialogFragment
import androidx.lifecycle.lifecycleScope
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citra.citra_emu.NativeLibrary

class MonoProfileDialog : DialogFragment() {
    private lateinit var editor: EditText
    private lateinit var status: TextView
    private var imported: String? = null
    private var exportText = ""
    private var busy = false
    private val open = registerForActivityResult(ActivityResultContracts.OpenDocument()) {
        if (it != null) runProfile("import", it)
    }
    private val create = registerForActivityResult(
        ActivityResultContracts.CreateDocument("application/octet-stream")
    ) {
        if (it != null) runProfile("write", it)
    }

    override fun onCreateDialog(savedInstanceState: Bundle?): Dialog {
        val context = requireContext()
        val box = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            val inset = (16 * resources.displayMetrics.density).toInt()
            setPadding(inset, inset, inset, inset)
        }
        status = TextView(context).apply { text = "Checking game revision…" }
        box.addView(status)
        box.addView(TextView(context).apply {
            text = "Mode 0 Auto · 1 Primary · 2 Overlay · 3 Dual\nOverlay 40–100% · Opacity 20–100%\nChanges apply on next launch."
        })
        editor = EditText(context).apply {
            typeface = Typeface.MONOSPACE
            textSize = 14f
            isEnabled = false
            minLines = 4
            maxLines = 8
            filters = arrayOf(android.text.InputFilter.LengthFilter(8192))
        }
        box.addView(editor)
        fun action(label: String, click: () -> Unit) {
            box.addView(Button(context).apply {
                text = label
                setOnClickListener { if (!busy) click() }
            })
        }
        action("Import .mono") { open.launch(arrayOf("*/*")) }
        action("Export .mono") { runProfile("export") }
        action("Save profile") {
            runProfile(if (editor.text.toString() == imported) "community" else "custom")
        }
        action("Restore built-in defaults") {
            MaterialAlertDialogBuilder(context)
                .setMessage("Remove the saved presentation profile for this game?")
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(android.R.string.ok) { _, _ -> runProfile("reset") }.show()
        }
        imported = savedInstanceState?.getString("imported")
        exportText = savedInstanceState?.getString("export").orEmpty()
        val draft = savedInstanceState?.getString("draft")
        if (draft.isNullOrEmpty()) runProfile("read") else {
            editor.isEnabled = true
            editor.setText(draft)
            status.text = savedInstanceState.getString("status")
        }
        return MaterialAlertDialogBuilder(context).setTitle("Mono3DS profile")
            .setView(ScrollView(context).apply { addView(box) })
            .setNegativeButton(android.R.string.cancel, null).create()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putString("draft", editor.text.toString())
        outState.putString("status", status.text.toString())
        outState.putString("export", exportText)
        outState.putString("imported", imported)
    }

    private fun runProfile(op: String, uri: Uri? = null) {
        if (busy) return
        busy = true
        val resolver = requireContext().contentResolver
        val source = requireArguments().getString("source")!!
        val draft = editor.text.toString()
        editor.isEnabled = false
        lifecycleScope.launch {
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    if (op == "write") {
                        require(exportText.isNotEmpty())
                        checkNotNull(resolver.openOutputStream(uri!!, "wt")).use {
                            it.write(exportText.toByteArray())
                        }
                        return@runCatching "Exported"
                    }
                    val body = if (op == "import") {
                        val bytes = ByteArray(8193)
                        var size = 0
                        checkNotNull(resolver.openInputStream(uri!!)).use {
                            while (size < bytes.size) {
                                val count = it.read(bytes, size, bytes.size - size)
                                if (count < 0) break
                                require(count > 0)
                                size += count
                            }
                        }
                        require(size in 1..8192)
                        String(bytes, 0, size, Charsets.UTF_8)
                    } else draft
                    NativeLibrary.monoProfile(NativeLibrary.getNativePath(Uri.parse(source)), op, body)
                }.getOrNull()
            }
            if (!isAdded) return@launch
            busy = false
            editor.isEnabled = true
            when {
                result == null -> status.text = "Check game access, profile format, revision and storage permission."
                op == "read" -> {
                    status.text = result.substringBefore('\n')
                    editor.setText(result.substringAfter('\n'))
                    if (status.text == "Community") imported = editor.text.toString()
                }
                op == "import" -> {
                    imported = result
                    editor.setText(result)
                    status.text = "Community · review before saving"
                }
                op == "export" -> {
                    exportText = result
                    create.launch("presentation.mono")
                }
                op == "write" -> status.text = result
                else -> dismiss()
            }
        }
    }
}
