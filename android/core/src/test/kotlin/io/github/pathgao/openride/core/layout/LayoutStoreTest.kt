package io.github.pathgao.openride.core.layout

import io.github.pathgao.openride.core.layout.LayoutEditor.Edit
import io.github.pathgao.openride.core.layout.LayoutSync.Event
import io.github.pathgao.openride.core.layout.LayoutSync.Phase
import io.github.pathgao.openride.core.state.Step
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

/** docs/design/app.md F10：草稿和「等连上自动应用」跨进程重启还在 */
class LayoutStoreTest {
    private fun LayoutSync.ok(e: Event) = (on(e) as Step.Ok).next
    private fun file() = File.createTempFile("layout-draft", ".json").also { it.delete(); it.deleteOnExit() }

    private val onDevice = Layout(listOf(Layout.Page(2, listOf("speed", "hr"))))

    @Test fun draftAndPendingApplySurviveARestart() {
        val f = file()
        // 连过码表、断开后改了、点了应用：在等连接
        val before = LayoutSync().ok(Event.LinkUp).ok(Event.DeviceRead(onDevice)).ok(Event.LinkDown)
            .ok(Event.Edit(Edit.Replace(0, 0, "power"))).ok(Event.Push)
        assertEquals(Phase.WAITING, before.phase)
        LayoutStore(f).save(before.saved())

        // 进程重启：新的存储对象从同一个文件读
        val after = LayoutStore(f).load()!!
        assertEquals(before.draft, after.draft)
        assertEquals(onDevice, after.onDevice)
        assertEquals(Phase.WAITING, after.phase)
        assertFalse(after.connected)
        assertFalse(after.editor.canUndo)

        // 连上后读到码表上的布局不会盖掉草稿，接着自动应用
        val up = after.ok(Event.LinkUp)
        assertEquals(Phase.SENDING, up.phase)
        assertEquals(before.draft, up.pushing)
    }

    @Test fun anEditedDraftIsNotReplacedByTheDeviceAfterRestart() {
        val f = file()
        LayoutStore(f).save(LayoutSync().ok(Event.Edit(Edit.SetCells(0, 6))).saved())
        val after = LayoutStore(f).load()!!
        assertEquals(Phase.IDLE, after.phase)
        val read = after.ok(Event.LinkUp).ok(Event.DeviceRead(onDevice))
        assertEquals(after.draft, read.draft)
        assertTrue(read.unsent)
    }

    @Test fun killedWhileApplyingComesBackWaiting() {
        val f = file()
        val sending = LayoutSync().ok(Event.LinkUp).ok(Event.DeviceRead(onDevice)).ok(Event.Edit(Edit.Swap(0, 0, 1))).ok(Event.Push)
        LayoutStore(f).save(sending.saved())
        assertEquals(Phase.WAITING, LayoutStore(f).load()!!.phase)
    }

    @Test fun missingOrBrokenFileMeansNoDraft() {
        val f = file()
        assertNull(LayoutStore(f).load())
        f.writeText("{\"version\":1,\"draft\":")
        assertNull(LayoutStore(f).load())
        f.writeText("""{"version":2,"draft":{},"onDevice":null,"pending":false}""")
        assertNull(LayoutStore(f).load())
    }
}
