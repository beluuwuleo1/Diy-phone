package io.beluuwuleo1.diyphoneflasher

import org.junit.Assert.assertArrayEquals
import org.junit.Test

class Esp32ProtocolTest {
    @Test fun flashEndRequestsRebootWithZeroWord() {
        assertArrayEquals(byteArrayOf(0, 0, 0, 0), Esp32Protocol.flashEndPayload(reboot = true))
    }

    @Test fun flashEndCanLeaveChipInLoader() {
        assertArrayEquals(byteArrayOf(1, 0, 0, 0), Esp32Protocol.flashEndPayload(reboot = false))
    }
}
