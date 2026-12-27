package io.beluuwuleo1.diyphoneflasher

import java.nio.ByteBuffer
import java.nio.ByteOrder

internal object Esp32Protocol {
    // ESP32 ROM FLASH_END expects 0 to request reboot, 1 to remain in loader.
    fun flashEndPayload(reboot: Boolean): ByteArray =
        ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN)
            .putInt(if (reboot) 0 else 1).array()

    fun flashBlockCount(imageSize: Int, blockSize: Int = 0x400): Int {
        require(imageSize > 0) { "Image must not be empty." }
        require(blockSize > 0) { "Block size must be positive." }
        return (imageSize + blockSize - 1) / blockSize
    }

    fun flashEraseSize(imageSize: Int, sectorSize: Int = 0x1000): Int {
        require(imageSize > 0) { "Image must not be empty." }
        require(sectorSize > 0) { "Sector size must be positive." }
        return ((imageSize + sectorSize - 1) / sectorSize) * sectorSize
    }
}
