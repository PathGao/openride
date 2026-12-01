package io.github.pathgao.openride.core.link

import kotlin.random.Random
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertNull

class FragmentsTest {
    private fun msg(n: Int) = Random(n).nextBytes(n)

    @Test fun roundTripAtSeveralMtus() {
        for (mtu in listOf(23, 185, 247, 517)) for (n in listOf(0, 1, mtu - 4, mtu - 3, 6159)) {
            val (frags, next) = Fragments.split(msg(n), mtu, 62)
            assertEquals(maxOf(1, (n + mtu - 5) / (mtu - 4)), frags.size)
            assertEquals((62 + frags.size) and 63, next)
            frags.forEach { assert(it.size <= mtu - 3) }
            val r = Reassembler(8192)
            val out = frags.mapNotNull { r.accept(it) }
            assertEquals(1, out.size)
            assertContentEquals(msg(n), out[0])
            assertEquals(0, r.errors)
        }
    }

    @Test fun singleFragmentHasStartAndEnd() {
        val f = Fragments.split(byteArrayOf(1, 2), 23, 5).first.single()
        assertEquals(0x80 or 0x40 or 5, f[0].toInt() and 0xff)
    }

    @Test fun sequenceJumpDropsHalfMessage() {
        val r = Reassembler(8192)
        val (a, s1) = Fragments.split(msg(100), 23, 0)
        val (b, _) = Fragments.split(msg(10), 23, s1 + 1)  // 跳过一个号
        assertNull(r.accept(a[0]))
        assertNull(r.accept(a[1]))
        // 新消息的 START 跳号：半条丢掉，新消息照收
        assertContentEquals(msg(10), r.accept(b[0]))
        assertEquals(1, r.errors)
    }

    @Test fun continuationWithoutStartIsDropped() {
        val r = Reassembler(8192)
        val (a, _) = Fragments.split(msg(100), 23, 0)
        a.drop(1).forEach { assertNull(r.accept(it)) }
        assert(r.errors >= 1)
        val (b, _) = Fragments.split(msg(5), 23, 0)
        r.reset()
        assertContentEquals(msg(5), r.accept(b[0]))
    }

    @Test fun startInTheMiddleRestarts() {
        val r = Reassembler(8192)
        val (a, s) = Fragments.split(msg(100), 23, 0)
        r.accept(a[0])
        val (b, _) = Fragments.split(msg(30), 23, 1)
        val got = b.mapNotNull { r.accept(it) }
        assertContentEquals(msg(30), got.single())
        assertEquals(1, r.errors)
    }

    @Test fun overMaxMessageIsDropped() {
        val r = Reassembler(100)
        val (a, s) = Fragments.split(msg(101), 23, 0)
        assert(a.mapNotNull { r.accept(it) }.isEmpty())
        assertEquals(1, r.errors)
        val (b, _) = Fragments.split(msg(100), 23, s)
        assertContentEquals(msg(100), b.mapNotNull { r.accept(it) }.single())
    }

    @Test fun firstFragmentOfConnectionMayHaveAnySequence() {
        val r = Reassembler(8192)
        assertContentEquals(msg(3), r.accept(Fragments.split(msg(3), 23, 37).first.single()))
        assertEquals(0, r.errors)
    }
}
