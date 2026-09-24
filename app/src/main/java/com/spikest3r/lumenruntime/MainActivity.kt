package com.spikest3r.lumenruntime

import android.Manifest
import android.annotation.SuppressLint
import android.content.ActivityNotFoundException
import android.content.Intent
import android.os.Bundle
import android.view.Menu
import android.view.MenuItem
import android.widget.Button
import android.widget.EditText
import android.widget.TextView
import android.widget.Toast
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.net.toUri
import android.app.AlertDialog
import android.content.Context
import android.content.IntentFilter
import android.graphics.Typeface
import android.os.BatteryManager
import android.os.Build
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.text.method.ScrollingMovementMethod
import android.util.Log
import android.widget.HorizontalScrollView
import android.widget.ScrollView
import androidx.annotation.RequiresPermission
import java.util.Locale

class MainActivity : AppCompatActivity() {
    companion object {
        init {
            System.loadLibrary("lumen_native")
        }
    }

    private lateinit var editorField: EditText
    private lateinit var consoleOutput: TextView
    private lateinit var buttonCompile: Button
    private lateinit var buttonRun: Button
    private lateinit var buttonDocs: Button

    private var vmThread: Thread? = null
    private var isRunning = false

    private var consoleLineCount = 0
    private val maxConsoleLines = 1000

    private val qrScanLauncher = registerForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) { result ->
        if (result.resultCode == RESULT_OK) {
            buttonCompile.isEnabled = false
            buttonRun.isEnabled = true
            editorField.isEnabled = false
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContentView(R.layout.activity_main)
        ViewCompat.setOnApplyWindowInsetsListener(findViewById(R.id.main)) { v, insets ->
            val systemBars = insets.getInsets(WindowInsetsCompat.Type.systemBars())
            v.setPadding(systemBars.left, systemBars.top, systemBars.right, systemBars.bottom)
            insets
        }

        editorField = findViewById(R.id.editorField)
        consoleOutput = findViewById(R.id.consoleOutput)

        buttonCompile = findViewById(R.id.btnCompile)
        buttonRun = findViewById(R.id.btnRun)
        buttonDocs = findViewById(R.id.btnDocs)

        buttonCompile.setOnClickListener { onCompile() }
        buttonRun.setOnClickListener { onRun() }
        buttonDocs.setOnClickListener { onDocs() }

        newFile()
        nativeSetActivityRef()
    }

    override fun onCreateOptionsMenu(menu: Menu): Boolean {
        menuInflater.inflate(R.menu.main_menu, menu)
        return true
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean {
        return when (item.itemId) {
            R.id.action_clear_console -> {
                clearConsole()
                true
            }
            R.id.action_new_file -> {
                newFile()
                true
            }
            R.id.action_scan_qr -> {
                launchQrActivity()
                true
            }
            R.id.action_disassemble -> {
                val disassembly = LumenBridge.disassemble()
                showAlertDialog("Disassembly", disassembly)
                true
            }
            R.id.action_example -> {
                showExamplesPopup()
                true
            }
            else -> super.onOptionsItemSelected(item)
        }
    }

    private fun launchQrActivity() {
        qrScanLauncher.launch(Intent(this, QrScanActivity::class.java))
    }

    private fun showExamplesPopup() {
        val names = arrayOf("age", "fizzbuzz", "temperature", "infinite_loop")
        val labels = arrayOf("Age Calculator", "FizzBuzz", "Temperature Converter", "Infinite Loop")
        AlertDialog.Builder(this)
            .setTitle("Examples")
            .setItems(labels) { _, index -> loadExample(names[index]) }
            .show()
    }

    private fun loadExample(exampleName: String) {
        val example = when (exampleName) {
            "age" -> """yearNow = 2026
userYear = 0
println('Hello, world!')
print('Enter your birth year: ')
userYear = inputInt()
age = yearNow - userYear
print('Your age: ')
println(age)
"""

            "fizzbuzz" -> """print('N=')
x = inputInt()
repeat x, n
n = n + 1
if n % 15 == 0
println('FizzBuzz')
elif n % 5 == 0
println('Buzz')
elif n % 3 == 0
println('Fizz')
else
println(n)
endif
endrepeat
"""

            "temperature" -> """function c2f(temp)
return temp * 9 / 5 + 32
endfunction

function f2c(temp)
result = temp - 32
return result * 5 / 9
endfunction

routine ask()
print('Temparature: ')
endroutine

routine show(result)
print('Result: ')
println(result)
endroutine

println('1. C to F')
println('2. F to C')
print('Select mode ')
mode = inputInt()
if mode == 1
ask()
temp = inputInt()
result = c2f(temp)
show(result)
elif mode == 2
ask()
temp = inputInt()
result = f2c(temp)
show(result)
else
println('Incorrect mode')
endif
"""

            "infinite_loop" -> """label loop
println('Hello, world!')
jump loop
"""

            else -> ""
        }

        newFile()
        editorField.setText(example)
    }

    private fun newFile() {
        buttonCompile.isEnabled = true
        buttonRun.isEnabled = false
        consoleOutput.text = ""
        editorField.setText("")
        editorField.isEnabled = true

        LumenBridge.setCompileFlagFalse()
    }

    private fun onCompile() {
        val source = editorField.text.toString()
        val result = LumenBridge.compileSource(source);

        buttonRun.isEnabled = LumenBridge.isCompiled()
    }

    private fun onRun() {
        if(isRunning) {
            Log.d("LumenExecution", "Stopping")
            onVmStop()
        } else {
            Log.d("LumenExecution", "Running")
            clearConsole()
            vmThread = Thread {
                val result = LumenBridge.runProgram()
                runOnUiThread { onExecutionFinish() }
            }.apply { start() }
            isRunning = true
            buttonRun.text = "Stop"
        }
    }

    private fun onVmStop() {
        if(!isRunning) return
        Log.d("LumenExecution", "onVmStop")
        LumenBridge.nativeRequestStop()
        vmThread?.join(2000)
        vmThread = null
        onExecutionFinish()
    }

    fun onExecutionFinish() {
        Log.d("LumenExecution", "onExecutionFinish")
        isRunning = false
        buttonRun.text = "Run"
    }

    private fun onDocs() {
        val intent = Intent(Intent.ACTION_VIEW, "https://lumen.olehsheremeta.com".toUri())
        try {
            startActivity(intent)
        } catch (_: ActivityNotFoundException) {
            Toast.makeText(applicationContext,
                "No browser available to open docs",
                Toast.LENGTH_LONG).show();
        }
    }

    private fun clearConsole() {
        consoleLineCount = 0
        consoleOutput.text = ""
    }

    fun showAlertDialog(title: String, message: String) {
        val textView = TextView(this).apply {
            text = message
            typeface = Typeface.MONOSPACE
            textSize = 13f
            setPadding(48, 32, 48, 32)
            setHorizontallyScrolling(true)
            movementMethod = ScrollingMovementMethod.getInstance()
        }

        val horizontalScroll = HorizontalScrollView(this).apply {
            addView(textView)
        }

        val verticalScroll = ScrollView(this).apply {
            addView(horizontalScroll)
        }

        AlertDialog.Builder(this)
            .setTitle(title)
            .setView(verticalScroll)
            .setPositiveButton("OK", null)
            .show()
    }

    fun onVmPrint(text: String) {
        runOnUiThread {
            val lineCount = text.count { it == '\n' } + 1
            if (lineCount <= maxConsoleLines) {
                consoleLineCount = lineCount
                consoleOutput.text = text
                val consoleScroll = findViewById<ScrollView>(R.id.consoleScroll)
                consoleScroll.post {
                    consoleScroll.fullScroll(ScrollView.FOCUS_DOWN)
                }
            } else {
                if (isRunning) {
                    Log.d("LumenOutput", "reached limit")
                    isRunning = false
                    LumenBridge.nativeRequestStop()
                    showAlertDialog(
                        "Output limit",
                        "Output limit reached (${maxConsoleLines} lines). Execution has been stopped!"
                    )
                }
            }
        }
    }

    fun requestStringInput(promptText: String) {
        runOnUiThread {
            val input = EditText(this)
            AlertDialog.Builder(this)
                .setTitle(promptText)
                .setView(input)
                .setCancelable(false)
                .setPositiveButton("OK") { _, _ ->
                    nativeOnStringInputResult(input.text.toString())
                }
                .setNegativeButton("Cancel") { _, _ ->
                    nativeOnStringInputResult(null)
                }
                .show()
        }
    }

    fun toast(message: String) {
        runOnUiThread {
            Toast.makeText(this, message, Toast.LENGTH_SHORT).show()
        }
    }

    @RequiresPermission(Manifest.permission.VIBRATE)
    @SuppressLint("ServiceCast")
    fun vibrate(millis: Long) {
        val manager = applicationContext.getSystemService(VIBRATOR_MANAGER_SERVICE) as VibratorManager
        val vibrator = manager.defaultVibrator
        vibrator.vibrate(VibrationEffect.createOneShot(millis, VibrationEffect.DEFAULT_AMPLITUDE))
    }

    fun batteryLevel(): Int {
        val intentFilter = IntentFilter(Intent.ACTION_BATTERY_CHANGED)
        val batteryStatus = applicationContext.registerReceiver(null, intentFilter)

        val level = batteryStatus?.getIntExtra(BatteryManager.EXTRA_LEVEL, -1) ?: -1
        val scale = batteryStatus?.getIntExtra(BatteryManager.EXTRA_SCALE, -1) ?: -1

        return if (level == -1 || scale == -1) -1 else (level * 100 / scale)
    }

    fun deviceInfo(): String {
        return buildString {
            appendLine("Manufacturer: ${Build.MANUFACTURER}")
            appendLine("Brand: ${Build.BRAND}")
            appendLine("Model: ${Build.MODEL}")
            appendLine("Device: ${Build.DEVICE}")
            appendLine("Product: ${Build.PRODUCT}")
            appendLine("Board: ${Build.BOARD}")
            appendLine("Hardware: ${Build.HARDWARE}")

            appendLine("Android: ${Build.VERSION.RELEASE}")
            appendLine("SDK: ${Build.VERSION.SDK_INT}")
            appendLine("Codename: ${Build.VERSION.CODENAME}")

            appendLine("ABI: ${Build.SUPPORTED_ABIS.joinToString()}")

            appendLine("Language: ${Locale.getDefault().language}")
            appendLine("Country: ${Locale.getDefault().country}")

            appendLine("Fingerprint: ${Build.FINGERPRINT}")
        }
    }

    external fun nativeOnStringInputResult(value: String?)
    external fun nativeSetActivityRef()
}