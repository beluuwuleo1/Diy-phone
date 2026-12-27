package io.beluuwuleo1.diyphoneflasher

import java.nio.ByteBuffer
import java.nio.ByteOrder

internal object Esp32Protocol {
    // ESP32 ROM FLASH_END expects 0 to request reboot, 1 to remain in loader.
    fun flashEndPayload(reboot: Boolean): ByteArray =
        ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN)
            .putInt(if (reboot) 0 else 1).array()
}
