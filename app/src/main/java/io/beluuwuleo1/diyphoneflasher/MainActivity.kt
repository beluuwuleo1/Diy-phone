package io.beluuwuleo1.diyphoneflasher

import android.app.Activity
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbManager
import android.os.Build
import android.os.Bundle
import android.view.Gravity
import android.view.View
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Spinner
import android.widget.TextView
import android.widget.Toast
import com.hoho.android.usbserial.driver.UsbSerialPort
import com.hoho.android.usbserial.driver.UsbSerialProber
import java.io.IOException
import java.util.concurrent.Executors
import org.json.JSONObject

class MainActivity : Activity() {
    companion object { private const val USB_PERMISSION = "io.beluuwuleo1.diyphoneflasher.USB_PERMISSION" }

    private lateinit var usbManager: UsbManager
    private lateinit var targetSpinner: Spinner
    private lateinit var connectButton: Button
    private lateinit var flashButton: Button
    private lateinit var statusText: TextView
    private lateinit var progressText: TextView
    private var serialPort: UsbSerialPort? = null
    private var usbConnection: android.hardware.usb.UsbDeviceConnection? = null
    private val executor = Executors.newSingleThreadExecutor()
    private var flashing = false

    private val permissionReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            if (intent.action != USB_PERMISSION) return
            val device = getUsbDeviceFromIntent(intent)
            if (intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false) && device != null) {
                connectDevice(device)
            } else {
                updateStatus("USB permission was not granted.")
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        usbManager = getSystemService(Context.USB_SERVICE) as UsbManager
        registerPermissionReceiver()
        buildUi()
        updateStatus("Connect your CYD with a USB-C OTG adapter and a data cable.")
    }

    private fun registerPermissionReceiver() {
        val filter = IntentFilter(USB_PERMISSION)
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(permissionReceiver, filter, Context.RECEIVER_NOT_EXPORTED)
        else registerLegacyReceiver(filter)
    }

    @Suppress("DEPRECATION")
    private fun registerLegacyReceiver(filter: IntentFilter) {
        registerReceiver(permissionReceiver, filter)
    }

    @Suppress("DEPRECATION")
    private fun getUsbDeviceFromIntent(intent: Intent): UsbDevice? {
        return if (Build.VERSION.SDK_INT >= 33) intent.getParcelableExtra(UsbManager.EXTRA_DEVICE, UsbDevice::class.java)
        else intent.getParcelableExtra(UsbManager.EXTRA_DEVICE) as? UsbDevice
    }

    private fun buildUi() {
        val scroll = ScrollView(this).apply { setBackgroundColor(0xFF080B10.toInt()) }
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(22), dp(28), dp(22), dp(30))
        }
        scroll.addView(root)
        setContentView(scroll)

        root.addView(text("DIY PHONE", 13, 0xFF9BFF69.toInt(), true))
        root.addView(text("Android Flasher", 31, 0xFFFFFFFF.toInt(), true).apply { setPadding(0, dp(8), 0, dp(4)) })
        root.addView(text("Flash DIY Phone firmware to your ESP32 CYD directly over USB OTG.", 15, 0xFFB6C0CC.toInt(), false))
        root.addView(card("1  DISPLAY VERSION"))
        targetSpinner = Spinner(this).apply {
            adapter = ArrayAdapter(this@MainActivity, android.R.layout.simple_spinner_dropdown_item,
                listOf("CYD • ILI9341 (standard)", "CYD • ST7789"))
        }
        root.addView(targetSpinner)
        root.addView(card("2  CONNECT YOUR CYD"))
        connectButton = button("Connect USB device") { requestUsbDevice() }
        root.addView(connectButton)
        root.addView(card("3  FLASH FIRMWARE"))
        root.addView(text("Use a USB-C OTG adapter and a USB data cable. Select the display controller that matches your board. Flashing replaces the installed firmware.", 13, 0xFFB6C0CC.toInt(), false))
        flashButton = button("Flash DIY Phone") { confirmFlash() }.apply { isEnabled = false }
        root.addView(flashButton)
        progressText = text("0% • Waiting for connection", 13, 0xFF9BFF69.toInt(), true)
        root.addView(progressText)
        root.addView(card("STATUS"))
        statusText = text("Ready.", 13, 0xFFB6C0CC.toInt(), false)
        root.addView(statusText)
        root.addView(card("IMPORTANT"))
        root.addView(text("• Keep the board connected until flashing finishes.\n• If auto-bootloader fails, hold BOOT while connecting and retry.\n• Some USB bridges need a compatible OTG adapter.\n• Choose ILI9341 or ST7789 correctly; a wrong choice can leave the screen blank.\n• This app writes the firmware images only; it does not erase the NVS settings partition.", 13, 0xFFB6C0CC.toInt(), false))
        root.addView(text("DIY Phone • ESP32 CYD • v1.0.0", 11, 0xFF6E7783.toInt(), false).apply {
            gravity = Gravity.CENTER
            setPadding(0, dp(24), 0, 0)
        })
    }

    private fun card(title: String): TextView = text(title, 12, 0xFF9BFF69.toInt(), true).apply {
        setPadding(0, dp(22), 0, dp(8))
    }

    private fun text(value: String, size: Int, color: Int, bold: Boolean): TextView =
        TextView(this).apply {
            text = value
            textSize = size.toFloat()
            setTextColor(color)
            if (bold) setTypeface(typeface, android.graphics.Typeface.BOLD)
            setPadding(0, dp(5), 0, dp(5))
        }

    private fun button(label: String, action: () -> Unit): Button = Button(this).apply {
        text = label
        isAllCaps = false
        setOnClickListener { action() }
        setPadding(dp(12), dp(8), dp(12), dp(8))
    }

    private fun dp(value: Int): Int = (value * resources.displayMetrics.density).toInt()

    private fun updateStatus(message: String) {
        runOnUiThread { statusText.text = message }
    }

    private fun requestUsbDevice() {
        val drivers = UsbSerialProber.getDefaultProber().findAllDrivers(usbManager)
        if (drivers.isEmpty()) {
            updateStatus("No supported USB serial device found. Connect the ESP32 using a data cable and OTG adapter. CH340, CP210x and CDC devices are supported when recognized by the USB serial driver.")
            return
        }
        val device = drivers.first().device
        if (usbManager.hasPermission(device)) connectDevice(device) else {
            val intent = Intent(USB_PERMISSION).setPackage(packageName)
            val flags = PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_MUTABLE
            val permissionIntent = PendingIntent.getBroadcast(this, 0, intent, flags)
            usbManager.requestPermission(device, permissionIntent)
            updateStatus("Waiting for Android USB permission…")
        }
    }

    private fun connectDevice(device: UsbDevice) {
        try {
            val driver = UsbSerialProber.getDefaultProber().probeDevice(device)
                ?: throw IOException("No serial driver is available for this USB bridge.")
            val connection = usbManager.openDevice(device) ?: throw IOException("Android could not open the USB device.")
            val port = driver.ports.firstOrNull() ?: throw IOException("The USB device has no serial port.")
            try {
                port.open(connection)
                port.setParameters(115200, 8, UsbSerialPort.STOPBITS_1, UsbSerialPort.PARITY_NONE)
            } catch (e: Exception) {
                try { port.close() } catch (_: Exception) {}
                connection.close()
                throw e
            }
            try { serialPort?.close() } catch (_: Exception) {}
            try { usbConnection?.close() } catch (_: Exception) {}
            serialPort = port
            usbConnection = connection
            flashButton.isEnabled = true
            updateStatus("Connected: " + (device.productName ?: "USB serial device") + ". Ready to flash.")
        } catch (e: Exception) {
            updateStatus("Connection failed: " + (e.message ?: "unknown USB error"))
        }
    }

    private fun confirmFlash() {
        if (serialPort == null) {
            updateStatus("Connect the ESP32 first.")
            return
        }
        android.app.AlertDialog.Builder(this)
            .setTitle("Flash DIY Phone?")
            .setMessage("This writes new firmware to the ESP32. Select the correct display controller and keep USB connected until the process completes.")
            .setNegativeButton("Cancel", null)
            .setPositiveButton("Flash") { _, _ -> startFlash() }
            .show()
    }

    private fun startFlash() {
        val port = serialPort ?: return
        if (flashing) return
        flashing = true
        connectButton.isEnabled = false
        flashButton.isEnabled = false
        progressText.text = "0% • Preparing firmware"
        val target = if (targetSpinner.selectedItemPosition == 1) "st7789" else "ili9341"
        executor.execute {
            try {
                val images = loadFirmware(target)
                Esp32Flasher(port).flash(images) { percent, message ->
                    runOnUiThread { progressText.text = "$percent% • $message" }
                }
                updateStatus("Success! Firmware was written. The board should restart shortly.")
            } catch (e: Exception) {
                updateStatus("Flash failed: " + (e.message ?: e.javaClass.simpleName) + ". Check the cable/BOOT button and retry.")
            } finally {
                flashing = false
                runOnUiThread {
                    connectButton.isEnabled = true
                    flashButton.isEnabled = serialPort != null
                }
            }
        }
    }

    private fun loadFirmware(target: String): List<FirmwareImage> {
        val manifest = assets.open("firmware/manifest.json").bufferedReader().use { JSONObject(it.readText()) }
        val targetObject = manifest.getJSONObject("targets").getJSONObject(target)
        val files = targetObject.getJSONArray("files")
        val result = ArrayList<FirmwareImage>()
        for (i in 0 until files.length()) {
            val item = files.getJSONObject(i)
            val path = item.getString("path")
            val address = item.getString("address").removePrefix("0x").toLong(16).toInt()
            val bytes = assets.open("firmware/$path").use { it.readBytes() }
            if (bytes.isEmpty()) throw IOException("Firmware image $path is empty.")
            result.add(FirmwareImage(path.substringAfterLast('/'), address, bytes))
        }
        if (result.size != 4) throw IOException("Firmware package is incomplete (expected four images).")
        return result
    }

    override fun onDestroy() {
        try { unregisterReceiver(permissionReceiver) } catch (_: Exception) {}
        try { serialPort?.close() } catch (_: Exception) {}
        try { usbConnection?.close() } catch (_: Exception) {}
        executor.shutdownNow()
        super.onDestroy()
    }
}
