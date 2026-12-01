package io.github.pathgao.openride.core.link

import io.github.pathgao.openride.link.DeviceMsg
import io.github.pathgao.openride.link.GetSettings
import io.github.pathgao.openride.link.PhoneMsg
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class RequestTableTest {
    private val get = PhoneMsg.newBuilder().setGetSettings(GetSettings.getDefaultInstance()).build()
    private fun reply(req: Int) = DeviceMsg.newBuilder().setReq(req).build()

    @Test fun reqCountsFromOneAndAtMostFourInFlight() {
        val t = RequestTable<String>()
        val sent = (1..5).flatMap { t.submit(get, "r$it", 0).send }
        assertEquals(listOf(1, 2, 3, 4), sent.map { it.req })
        val s = t.onReply(reply(2), 10)
        assertEquals("r2", (s.done.single() as RequestTable.Outcome.Reply).tag)
        assertEquals(listOf(5), s.send.map { it.req })
    }

    @Test fun timeoutRetriesOnceWithSameReqThenFails() {
        val t = RequestTable<String>()
        t.submit(get, "a", 0)
        assertTrue(t.tick(4_999).send.isEmpty())
        assertEquals(listOf(1), t.tick(5_000).send.map { it.req })
        assertTrue(t.tick(9_999).done.isEmpty())
        val s = t.tick(10_000)
        assertEquals(listOf<RequestTable.Outcome<String>>(RequestTable.Outcome.Failed("a")), s.done)
        assertEquals(0, t.pending)
    }

    @Test fun lateReplyAfterFailureIsIgnored() {
        val t = RequestTable<String>()
        t.submit(get, "a", 0); t.tick(5_000); t.tick(10_000)
        assertTrue(t.onReply(reply(1), 10_001).done.isEmpty())
    }

    @Test fun resetFailsEverythingAndRestartsNumbering() {
        val t = RequestTable<String>()
        repeat(6) { t.submit(get, "r$it", 0) }
        assertEquals(6, t.reset().size)
        assertEquals(1, t.submit(get, "x", 0).send.single().req)
    }
}
