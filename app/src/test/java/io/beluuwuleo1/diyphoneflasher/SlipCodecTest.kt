package io.beluuwuleo1.diyphoneflasher

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Test

class SlipCodecTest {
    @Test fun escapesAndRestoresReservedBytes() {
        val source = byteArrayOf(0x01, 0xC0.toByte(), 0xDB.toByte(), 0x02)
        val encoded = SlipCodec.encode(source)
        assertEquals(0xC0, encoded.first().toInt() and 0xFF)
        assertEquals(0xC0, encoded.last().toInt() and 0xFF)
        assertArrayEquals(source, SlipCodec.decode(encoded.copyOfRange(1, encoded.size - 1)))
    }

    @Test fun emptyPayloadRoundTrips() {
        assertArrayEquals(byteArrayOf(), SlipCodec.decode(byteArrayOf()))
    }
}
