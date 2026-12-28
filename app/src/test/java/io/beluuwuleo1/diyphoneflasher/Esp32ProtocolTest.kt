package io.beluuwuleo1.diyphoneflasher

import org.junit.Assert.assertArrayEquals\nimport org.junit.Assert.assertEquals
import org.junit.Test

class Esp32ProtocolTest {
    @Test fun flashEndRequestsRebootWithZeroWord() {
        assertArrayEquals(byteArrayOf(0, 0, 0, 0), Esp32Protocol.flashEndPayload(reboot = true))
    }

    @Test fun flashEndCanLeaveChipInLoader() {
        assertArrayEquals(byteArrayOf(1, 0, 0, 0), Esp32Protocol.flashEndPayload(reboot = false))
    }

    @Test fun packetCountUsesActualImageSizeNotSectorRoundedSize() {
        assertEquals(1, Esp32Protocol.flashBlockCount(1))
        assertEquals(1, Esp32Protocol.flashBlockCount(0x400))
        assertEquals(2, Esp32Protocol.flashBlockCount(0x401))
        assertEquals(4, Esp32Protocol.flashBlockCount(0x1000))
    }

    @Test fun eraseRegionRoundsUpToFlashSector() {
        assertEquals(0x1000, Esp32Protocol.flashEraseSize(1))
        assertEquals(0x1000, Esp32Protocol.flashEraseSize(0x1000))
        assertEquals(0x2000, Esp32Protocol.flashEraseSize(0x1001))
    }
}
