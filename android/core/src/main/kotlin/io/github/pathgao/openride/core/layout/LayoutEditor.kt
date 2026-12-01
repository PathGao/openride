package io.github.pathgao.openride.core.layout

import io.github.pathgao.openride.core.generated.LayoutFields
import io.github.pathgao.openride.core.state.Step

/**
 * 布局草稿和它的撤销 / 重做（docs/design/app.md F10）。每个编辑是一个纯函数：合法就压一步历史，
 * 做出固件画不了的布局（格数不在 ui.md 6.1、超过 8 页、插件格超过 4 个……）就拒绝并说明原因，草稿不变。
 */
data class LayoutEditor(
    private val past: List<Layout>,
    val current: Layout,
    private val future: List<Layout> = emptyList(),
) {
    constructor(start: Layout) : this(emptyList(), start)

    val canUndo get() = past.isNotEmpty()
    val canRedo get() = future.isNotEmpty()

    sealed interface Edit {
        /** 拖动：把 [from] 格拖到 [to] 格上，两格互换 */
        data class Swap(val page: Int, val from: Int, val to: Int) : Edit
        /** 把一格换成另一个字段 */
        data class Replace(val page: Int, val cell: Int, val key: String) : Edit
        /** 改格数（ui.md 6.1 的预设，格子大小随格数定）。变多时补常用字段，变少时去掉末尾的格 */
        data class SetCells(val page: Int, val cells: Int) : Edit
        /** 删掉一格：只在少一格仍是合法格数时可以 */
        data class RemoveCell(val page: Int, val cell: Int) : Edit
        data class AddPage(val after: Int) : Edit
        data class RemovePage(val page: Int) : Edit
        data class MovePage(val from: Int, val to: Int) : Edit
        data object Reset : Edit
    }

    fun apply(e: Edit): Step<LayoutEditor> {
        val pages = current.pages
        fun page(i: Int) = pages.getOrNull(i)
        val next: Layout = when (e) {
            is Edit.Swap -> {
                val p = page(e.page) ?: return no("没有这一页")
                if (e.from !in p.fields.indices || e.to !in p.fields.indices) return no("没有这一格")
                if (e.from == e.to) return no("位置没变")
                val f = p.fields.toMutableList().also { val t = it[e.from]; it[e.from] = it[e.to]; it[e.to] = t }
                withPage(e.page, p.copy(fields = f))
            }
            is Edit.Replace -> {
                val p = page(e.page) ?: return no("没有这一页")
                if (e.cell !in p.fields.indices) return no("没有这一格")
                if (!known(e.key)) return no("码表不认识这个字段：${e.key}")
                if (p.fields[e.cell] == e.key) return no("已经是这个字段")
                withPage(e.page, p.copy(fields = p.fields.toMutableList().also { it[e.cell] = e.key }))
            }
            is Edit.SetCells -> {
                val p = page(e.page) ?: return no("没有这一页")
                if (e.cells !in Layout.CELLS) return no("码表不支持 ${e.cells} 格，可选 ${Layout.CELLS.joinToString("、")}")
                if (e.cells == p.cells) return no("已经是 ${e.cells} 格")
                withPage(e.page, resize(p, e.cells))
            }
            is Edit.RemoveCell -> {
                val p = page(e.page) ?: return no("没有这一格")
                if (e.cell !in p.fields.indices) return no("没有这一格")
                val n = p.cells - 1
                if (n !in Layout.CELLS) return no(if (n == 0) "每页至少 1 格，要去掉整页请删除这一页" else "码表不支持 $n 格，改格数为 ${Layout.CELLS.last { it < n }} 格")
                withPage(e.page, Page(n, p.fields.filterIndexed { i, _ -> i != e.cell }))
            }
            is Edit.AddPage -> {
                if (pages.size >= Layout.MAX_PAGES) return no("最多 ${Layout.MAX_PAGES} 页")
                if (e.after !in -1..pages.lastIndex) return no("没有这一页")
                Layout(pages.toMutableList().also { it.add(e.after + 1, NEW_PAGE) })
            }
            is Edit.RemovePage -> {
                if (page(e.page) == null) return no("没有这一页")
                if (pages.size == 1) return no("至少要留 1 页")
                Layout(pages.filterIndexed { i, _ -> i != e.page })
            }
            is Edit.MovePage -> {
                if (e.from !in pages.indices || e.to !in pages.indices) return no("没有这一页")
                if (e.from == e.to) return no("位置没变")
                Layout(pages.toMutableList().also { it.add(e.to, it.removeAt(e.from)) })
            }
            Edit.Reset -> if (current == Layout.DEFAULT) return no("已经是默认布局") else Layout.DEFAULT
        }
        next.problem()?.let { return no(it) }
        return Step.Ok(LayoutEditor((past + current).takeLast(HISTORY), next))
    }

    fun undo(): Step<LayoutEditor> =
        if (past.isEmpty()) no("没有可撤销的") else Step.Ok(LayoutEditor(past.dropLast(1), past.last(), listOf(current) + future))

    fun redo(): Step<LayoutEditor> =
        if (future.isEmpty()) no("没有可重做的") else Step.Ok(LayoutEditor(past + current, future.first(), future.drop(1)))

    private fun withPage(i: Int, p: Page) = Layout(current.pages.toMutableList().also { it[i] = p })

    private fun no(why: String) = Step.Rejected(why)

    companion object {
        /** 撤销最多退回的步数 */
        const val HISTORY = 50
        /** 新加的一页：4 格常用字段 */
        val NEW_PAGE = Page(4, listOf("speed", "distance", "timer_time", "hr"))
        /** 加格时按这个顺序补页面上还没有的字段，补完再按 ui.md 6.2 的顺序 */
        private val FILL = listOf("speed", "distance", "timer_time", "hr", "power", "cadence", "ascent", "grade", "avg_speed", "clock")

        fun known(key: String) = LayoutField.of(key) != null || key.startsWith(LayoutField.PLUGIN_PREFIX)

        private fun resize(p: Page, n: Int): Page {
            if (n < p.cells) return Page(n, p.fields.take(n))
            val pool = (FILL + LayoutFields.ALL.map { it.key }).distinct().filter { it !in p.fields }
            return Page(n, p.fields + pool.take(n - p.cells))
        }
    }
}

private typealias Page = Layout.Page
