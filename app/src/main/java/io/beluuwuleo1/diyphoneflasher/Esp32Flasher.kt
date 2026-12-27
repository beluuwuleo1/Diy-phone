package io.beluuwuleo1.diyphoneflasher

import android.os.SystemClock
import com.hoho.android.usbserial.driver.UsbSerialPort
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.min

internal data class FirmwareImage(val name: String, val address: Int, val bytes: ByteArray)

internal class Esp32Flasher(private val port: UsbSerialPort) {
    companion object {
        private const val SYNC = 0x08
        private const val SPI_ATTACH = 0x0D
        private const val FLASH_BEGIN = 0x02
        private const val FLASH_DATA = 0x03
        private const val FLASH_END = 0x04
        private const val BLOCK_SIZE = 0x400
        private const val SECTOR_SIZE = 0x1000
    }

    fun flash(images: List<FirmwareImage>, progress: (Int, String) -> Unit) {
        require(images.isNotEmpty()) { "No firmware images were bundled." }
        progress(1, "Entering ESP32 download mode…")
        enterBootloader()
        progress(4, "Synchronizing with ESP32…")
        synchronize()
        command(SPI_ATTACH, ByteArray(8), timeoutMs = 3000)
        var totalBytes = images.sumOf { it.bytes.size }.coerceAtLeast(1)
        var written = 0
        images.forEachIndexed { imageIndex, image ->
            if (image.bytes.isEmpty()) throw IOException("${image.name} is empty.")
            progress(5 + (written * 90 / totalBytes), "Preparing ${image.name}…")
            val eraseSize = Esp32Protocol.flashEraseSize(image.bytes.size, SECTOR_SIZE)
            // FLASH_BEGIN's packet count is based on the actual image byte count,
            // not the sector-rounded erase size.
            val blocks = Esp32Protocol.flashBlockCount(image.bytes.size, BLOCK_SIZE)
            val begin = ByteBuffer.allocate(16).order(ByteOrder.LITTLE_ENDIAN)
                .putInt(eraseSize).putInt(blocks).putInt(BLOCK_SIZE).putInt(image.address).array()
            command(FLASH_BEGIN, begin, timeoutMs = 10000)
            var sequence = 0
            var offset = 0
            while (offset < image.bytes.size) {
                val count = min(BLOCK_SIZE, image.bytes.size - offset)
                val block = ByteArray(BLOCK_SIZE) { 0xFF.toByte() }
                System.arraycopy(image.bytes, offset, block, 0, count)
                var checksum = 0xEF
                block.forEach { checksum = checksum xor (it.toInt() and 0xFF) }
                val payload = ByteBuffer.allocate(16 + BLOCK_SIZE).order(ByteOrder.LITTLE_ENDIAN)
                    .putInt(BLOCK_SIZE).putInt(sequence).putInt(0).putInt(0).put(block).array()
                command(FLASH_DATA, payload, checksum, 10000)
                offset += count
                sequence++
                written += count
                val percent = 5 + (written * 90 / totalBytes)
                progress(percent.coerceAtMost(95), "Writing ${image.name}: ${offset * 100 / image.bytes.size}%")
            }
        }
        // End the complete multi-image download once, then reboot into the new firmware.
        command(FLASH_END, Esp32Protocol.flashEndPayload(reboot = true), timeoutMs = 5000)
        progress(98, "Firmware written. Resetting the board into normal boot…")
        try {
            resetToApplication()
        } catch (e: Exception) {
            throw IOException("Firmware was written, but automatic restart failed. Press the board's RESET/EN button to start it.", e)
        }
        progress(100, "Flash completed. The ESP32 has been restarted.")
    }

    private fun enterBootloader() {
        try {
            port.purgeHwBuffers(true, true)
            // Common ESP32 auto-reset circuit: DTR drives GPIO0 and RTS drives EN.
            port.setDTR(false)
            port.setRTS(true)
            SystemClock.sleep(100)
            port.setDTR(true)
            port.setRTS(false)
            SystemClock.sleep(100)
            port.setDTR(false)
            port.setRTS(false)
            SystemClock.sleep(900)
            port.purgeHwBuffers(true, true)
        } catch (e: Exception) {
            throw IOException("Could not reset the board into download mode: ${e.message}", e)
        }
    }

    private fun synchronize() {
        val payload = byteArrayOf(0x07, 0x07, 0x12, 0x20) + ByteArray(32) { 0x55 }
        var last: Exception? = null
        repeat(8) {
            try {
                command(SYNC, payload, timeoutMs = 1200)
                // ESP32 ROM bootloaders commonly emit several SYNC replies for one request.
                // Drain the remaining replies so they cannot be mistaken for SPI_ATTACH's reply.
                try {
                    while (true) readFrame(120)
                } catch (_: IOException) {
                    // A quiet serial line marks the end of the SYNC reply burst.
                }
                return
            } catch (e: Exception) {
                last = e
                SystemClock.sleep(150)
            }
        }
        throw IOException("ESP32 did not answer SYNC. Try holding BOOT while connecting, then retry.", last)
    }

    private fun command(opcode: Int, payload: ByteArray, checksum: Int = 0, timeoutMs: Int = 3000): ByteArray {
        val header = ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN)
            .put(0x00.toByte()).put(opcode.toByte()).putShort(payload.size.toShort()).putInt(checksum).array()
        val packet = header + payload
        port.write(SlipCodec.encode(packet), 2000)
        val response = readFrame(timeoutMs)
        if (response.size < 8) throw IOException("Short response from ESP32 for command 0x${opcode.toString(16)}.")
        if ((response[0].toInt() and 0xFF) != 1 || (response[1].toInt() and 0xFF) != opcode) {
            throw IOException("Unexpected ESP32 response for command 0x${opcode.toString(16)}.")
        }
        val responseLength = (response[2].toInt() and 0xFF) or ((response[3].toInt() and 0xFF) shl 8)
        // ESP32 ROM responses carry four trailing status/reserved bytes in the data field.
        if (responseLength < 4 || response.size < 8 + responseLength) {
            throw IOException("Incomplete response from ESP32 for command 0x${opcode.toString(16)}.")
        }
        val statusIndex = 8 + responseLength - 4
        val status = response[statusIndex].toInt() and 0xFF
        val detail = response[statusIndex + 1].toInt() and 0xFF
        if (status != 0 || detail != 0) {
            throw IOException("ESP32 rejected command 0x${opcode.toString(16)} (status $status/$detail).")
        }
        return response.copyOfRange(8, statusIndex)
    }

    private fun readFrame(timeoutMs: Int): ByteArray {
        val deadline = SystemClock.elapsedRealtime() + timeoutMs
        val frame = ByteArrayOutputStream()
        val buffer = ByteArray(512)
        var started = false
        while (SystemClock.elapsedRealtime() < deadline) {
            val remaining = (deadline - SystemClock.elapsedRealtime()).coerceAtLeast(1).toInt()
            val count = port.read(buffer, min(500, remaining))
            for (i in 0 until count) {
                val value = buffer[i].toInt() and 0xFF
                if (value == 0xC0) {
                    if (started && frame.size() > 0) return SlipCodec.decode(frame.toByteArray())
                    started = true
                    frame.reset()
                } else if (started) {
                    frame.write(value)
                }
            }
        }
        throw IOException("Timed out waiting for ESP32. Check the USB cable and BOOT mode.")
    }

    private fun resetToApplication() {
        // ESP32 ROM FLASH_END is not a reliable physical reset; force EN low/high
        // while keeping GPIO0 high so the chip boots the flashed application.
        port.setDTR(false)
        port.setRTS(true)
        SystemClock.sleep(100)
        port.setRTS(false)
        SystemClock.sleep(900)
    }
}
