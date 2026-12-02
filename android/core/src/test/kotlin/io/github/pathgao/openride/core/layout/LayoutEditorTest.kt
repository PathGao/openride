package io.github.pathgao.openride.core.layout

import io.github.pathgao.openride.core.generated.LayoutFields
import io.github.pathgao.openride.core.layout.LayoutEditor.Edit
import io.github.pathgao.openride.core.state.Step
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertNull
import kotlin.test.assertTrue

/** docs/design/app.md F10：布局模型、网格规则、撤销重做 */
class LayoutEditorTest {
    private val start = LayoutEditor(Layout.DEFAULT)

    private fun LayoutEditor.ok(e: Edit): LayoutEditor = apply(e).let { assertIs<Step.Ok<LayoutEditor>>(it, "$e 被拒绝：$it"); it.next }
    private fun LayoutEditor.rejected(e: Edit): String = apply(e).let { assertIs<Step.Rejected>(it, "$e 应被拒绝"); it.why }

    @Test fun dragSwapsTwoCells() {
        val e = start.ok(Edit.Swap(0, 0, 3))
        assertEquals(listOf("hr", "distance", "timer_time", "speed"), e.current.pages[0].fields)
        start.rejected(Edit.Swap(0, 1, 1))
        start.rejected(Edit.Swap(0, 0, 4))
        start.rejected(Edit.Swap(9, 0, 1))
    }

    @Test fun replaceSwapsTheFieldNotThePosition() {
        val e = start.ok(Edit.Replace(0, 0, "power_3s"))
        assertEquals("power_3s", e.current.pages[0].fields[0])
        assertEquals(4, e.current.pages[0].cells)
        start.rejected(Edit.Replace(0, 0, "speed"))
        start.rejected(Edit.Replace(0, 0, "no_such_key"))
    }

    @Test fun onlyFirmwareCellCountsAreAccepted() {
        listOf(0, 7, 9, 11).forEach { start.rejected(Edit.SetCells(0, it)) }
        Layout.CELLS.filter { it != 4 }.forEach { n ->
            val p = start.ok(Edit.SetCells(0, n)).current.pages[0]
            assertEquals(n, p.cells); assertEquals(n, p.fields.size)
        }
    }

    @Test fun growingFillsFieldsNotOnThePageShrinkingDropsTheTail() {
        val grown = start.ok(Edit.SetCells(0, 6)).current.pages[0]
        assertEquals(listOf("speed", "distance", "timer_time", "hr", "power", "cadence"), grown.fields)
        assertEquals(listOf("speed", "distance"), start.ok(Edit.SetCells(0, 2)).current.pages[0].fields)
    }

    @Test fun removingACellOnlyWhenOneLessIsStillAGrid() {
        assertEquals(listOf("speed", "timer_time", "hr"), start.ok(Edit.RemoveCell(0, 1)).current.pages[0].fields)
        // 8 格少一格是 7 格，码表画不了
        start.rejected(Edit.RemoveCell(1, 0))
        val one = start.ok(Edit.SetCells(0, 1))
        one.rejected(Edit.RemoveCell(0, 0))
    }

    @Test fun pagesBetweenOneAndEight() {
        var e = start
        repeat(Layout.MAX_PAGES - 3) { e = e.ok(Edit.AddPage(e.current.pages.lastIndex)) }
        assertEquals(8, e.current.pages.size)
        e.rejected(Edit.AddPage(0))
        var one = start.ok(Edit.RemovePage(0)).ok(Edit.RemovePage(0))
        assertEquals(1, one.current.pages.size)
        one.rejected(Edit.RemovePage(0))
        one = one.ok(Edit.AddPage(-1))
        assertEquals(LayoutEditor.NEW_PAGE, one.current.pages[0])
    }

    @Test fun movePage() {
        val e = start.ok(Edit.MovePage(2, 0))
        assertEquals(Layout.DEFAULT.pages[2], e.current.pages[0])
        assertEquals(Layout.DEFAULT.pages[0], e.current.pages[1])
    }

    @Test fun atMostFourDistinctPluginCells() {
        var e = start.ok(Edit.SetCells(1, 10))
        (0 until 4).forEach { e = e.ok(Edit.Replace(1, it, "plugin:com.example/k$it")) }
        // 同一个插件格再用一次不算新的
        e = e.ok(Edit.Replace(1, 4, "plugin:com.example/k0"))
        assertTrue(e.rejected(Edit.Replace(1, 5, "plugin:com.example/k4")).contains("4"))
        assertTrue(e.rejected(Edit.Replace(1, 1, "plugin:" + "x".repeat(60))).contains("太长"))
    }

    @Test fun undoRedoWalkTheHistoryAndANewEditDropsRedo() {
        val a = start.ok(Edit.Replace(0, 0, "power"))
        val b = a.ok(Edit.SetCells(0, 6))
        val back = (b.undo() as Step.Ok).next
        assertEquals(a.current, back.current)
        val back2 = (back.undo() as Step.Ok).next
        assertEquals(Layout.DEFAULT, back2.current)
        assertIs<Step.Rejected>(back2.undo())
        assertEquals(a.current, (back2.redo() as Step.Ok).next.current)
        val branched = back2.ok(Edit.Swap(0, 0, 1))
        assertFalse(branched.canRedo)
        assertIs<Step.Rejected>(branched.redo())
    }

    @Test fun rejectedEditsLeaveNoHistory() {
        start.rejected(Edit.SetCells(0, 7))
        assertFalse(start.canUndo)
    }

    @Test fun resetGoesBackToTheFirmwareDefaultAndIsUndoable() {
        val edited = start.ok(Edit.RemovePage(1))
        val reset = edited.ok(Edit.Reset)
        assertEquals(Layout.DEFAULT, reset.current)
        assertEquals(edited.current, (reset.undo() as Step.Ok).next.current)
        start.rejected(Edit.Reset)
    }

    @Test fun historyIsBounded() {
        var e = start
        repeat(LayoutEditor.HISTORY + 10) { i -> e = e.ok(Edit.Swap(0, i % 2, 1 - i % 2)) }
        var n = 0
        while (true) { e = (e.undo() as? Step.Ok)?.next ?: break; n++ }
        assertEquals(LayoutEditor.HISTORY, n)
    }

    @Test fun jsonMatchesTheFirmwareFormatAndRoundTrips() {
        val json = Layout(listOf(Layout.Page(2, listOf("speed", "plugin:a.b/c")))).toJson()
        assertEquals("""{"version":1,"pages":[{"cells":2,"fields":["speed","plugin:a.b/c"]}]}""", json)
        assertEquals(Layout.DEFAULT, Layout.fromJson(Layout.DEFAULT.toJson()))
        assertNull(Layout.fromJson("""{"version":2,"pages":[]}"""))
        assertNull(Layout.fromJson("""{"version":1,"pages":[{"cells":7,"fields":["speed","speed","speed","speed","speed","speed","speed"]}]}"""))
        assertNull(Layout.fromJson("not json"))
    }

    @Test fun defaultAndFieldTableUseOnlyKnownKeys() {
        assertNull(Layout.DEFAULT.problem())
        Layout.DEFAULT.pages.flatMap { it.fields }.forEach { assertTrue(LayoutField.of(it) != null, it) }
        assertEquals(LayoutFields.ALL.size, LayoutFields.ALL.map { it.key }.distinct().size)
        assertEquals("功率", LayoutField.of("power_3s")?.group)
    }
}
