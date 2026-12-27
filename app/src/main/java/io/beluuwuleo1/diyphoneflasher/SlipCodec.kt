package io.beluuwuleo1.diyphoneflasher

import java.io.ByteArrayOutputStream

internal object SlipCodec {
    fun encode(data: ByteArray): ByteArray {
        val out = ByteArrayOutputStream(data.size + 8)
        out.write(0xC0)
        data.forEach { byte ->
            when (byte.toInt() and 0xFF) {
                0xC0 -> { out.write(0xDB); out.write(0xDC) }
                0xDB -> { out.write(0xDB); out.write(0xDD) }
                else -> out.write(byte.toInt() and 0xFF)
            }
        }
        out.write(0xC0)
        return out.toByteArray()
    }

    fun decode(frame: ByteArray): ByteArray {
        val out = ByteArrayOutputStream(frame.size)
        var i = 0
        while (i < frame.size) {
            val b = frame[i].toInt() and 0xFF
            if (b == 0xDB) {
                require(i + 1 < frame.size) { "Truncated SLIP escape" }
                when (frame[++i].toInt() and 0xFF) {
                    0xDC -> out.write(0xC0)
                    0xDD -> out.write(0xDB)
                    else -> error("Invalid SLIP escape")
                }
            } else {
                out.write(b)
            }
            i++
        }
        return out.toByteArray()
    }
}
