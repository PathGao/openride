package io.github.pathgao.openride.core.map

import io.github.pathgao.openride.link.DeviceHello
import kotlin.test.Test
import kotlin.test.assertEquals

/** PROTOCOL §13.4 出图边长，和固件 test_link.c 的 frame_side 用同一组数 */
class FrameSizeTest {
    @Test fun bothPanels() {
        assertEquals(448, FrameSize.side(240, 320))
        assertEquals(640, FrameSize.side(320, 480))
    }

    @Test fun oldFirmwareWithoutSize() = assertEquals(448, FrameSize.side(0, 0))

    @Test fun deviceHello() {
        val d = DeviceHello.newBuilder().setDisplayWidth(320).setDisplayHeight(480).setMapFrameMaxBytes(640 * 640 * 2).build()
        assertEquals(640, FrameSize.side(d))
        // 码表收不下整张时缩到收得下的边长
        assertEquals(512, FrameSize.side(d.toBuilder().setMapFrameMaxBytes(512 * 512 * 2).build()))
    }
}
