package io.github.pathgao.openride.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.Snackbar
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.pathgao.openride.core.light.LightConfig
import io.github.pathgao.openride.hub.LinkHub
import io.github.pathgao.openride.hub.LayoutHub
import io.github.pathgao.openride.hub.PairingHub
import io.github.pathgao.openride.hub.PhoneRideHub
import io.github.pathgao.openride.hub.clearNotice
import io.github.pathgao.openride.hub.uiNotice
import kotlinx.coroutines.delay

/** 四个标签（docs/design/app.md 第 2 节），按使用频率排 */
enum class Tab(val label: String, val icon: ImageVector) {
    RIDE("骑行", OrIcons.Ride), ROUTES("路线", OrIcons.Route), HISTORY("记录", OrIcons.History), DEVICE("码表", OrIcons.Device)
}

/** 二级页。从标签页压栈，返回出栈 */
sealed interface Page {
    data object AppSettings : Page
    data class RideDetail(val id: String) : Page
    data object Sensors : Page
    data object OfflineMaps : Page
    data class MapRegion(val name: String) : Page
    data object DataPages : Page
    data class DeviceSettings(val part: SettingsPart) : Page
    data object Plugins : Page
    data class PluginDetail(val id: String) : Page
    data object PhoneRide : Page
    data object Coach : Page
    data object Recorder : Page
    data object PlaceSearch : Page
}

/** 界面导航的唯一持有者：当前标签和二级页栈 */
class Nav {
    var tab by mutableStateOf(Tab.RIDE)
    val stack = mutableStateListOf<Page>()
    fun open(p: Page) { stack += p }
    fun back() { stack.removeLastOrNull() }
    fun go(t: Tab) { stack.clear(); tab = t }
}

@Composable
fun AppRoot(nav: Nav, light: LightConfig?, recorder: @Composable () -> Unit) {
    val link by LinkHub.state.collectAsStateWithLifecycle()
    LaunchedEffect(link) { PairingHub.onLink(link); PhoneRideHub.onLink(link); LayoutHub.onLink(link) }
    BackHandler(nav.stack.isNotEmpty()) { nav.back() }

    Box(Modifier.fillMaxSize().background(or.bg)) {
        when (val top = nav.stack.lastOrNull()) {
            null -> Column(Modifier.fillMaxSize()) {
                Box(Modifier.weight(1f)) {
                    when (nav.tab) {
                        Tab.RIDE -> HomeScreen(nav)
                        Tab.ROUTES -> RouteScreen(nav)
                        Tab.HISTORY -> HistoryScreen(nav)
                        Tab.DEVICE -> DeviceScreen(nav)
                    }
                }
                TabBar(nav)
            }
            Page.AppSettings -> AppSettingsScreen(nav)
            is Page.RideDetail -> RideDetailScreen(nav, top.id)
            Page.Sensors -> SensorsScreen(nav)
            Page.OfflineMaps -> OfflineMapsScreen(nav)
            is Page.MapRegion -> MapRegionScreen(nav, top.name)
            Page.DataPages -> DataPagesScreen(nav)
            is Page.DeviceSettings -> SubPage(top.part.title, nav::back) { SettingsScreen(light, top.part) }
            Page.Plugins -> PluginsScreen(nav)
            is Page.PluginDetail -> PluginDetailScreen(nav, top.id)
            Page.PhoneRide -> PhoneRideScreen(nav)
            Page.Coach -> CoachScreen(nav)
            Page.Recorder -> SubPage("录骑行数据", nav::back) { recorder() }
            Page.PlaceSearch -> PlaceSearchScreen(nav)
        }
        NoticeBar(Modifier.align(Alignment.BottomCenter).navigationBarsPadding().padding(bottom = 72.dp))
    }
}

@Composable
private fun TabBar(nav: Nav) {
    Column(Modifier.fillMaxWidth().background(or.bg).navigationBarsPadding()) {
        HorizontalDivider(color = or.line)
        Row(Modifier.fillMaxWidth().height(64.dp)) {
            Tab.entries.forEach { t ->
                val on = t == nav.tab
                Column(Modifier.weight(1f).fillMaxSize().clickable { nav.go(t) }, horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = androidx.compose.foundation.layout.Arrangement.Center) {
                    // 选中用前景色加粗，不用橙（橙只表示路）
                    Box(Modifier.size(width = 52.dp, height = 30.dp).background(if (on) or.block else or.bg, androidx.compose.foundation.shape.RoundedCornerShape(15.dp)), Alignment.Center) {
                        Icon(t.icon, null, Modifier.size(22.dp), tint = if (on) or.ink else or.ink2)
                    }
                    Text(t.label, fontSize = 12.sp, color = if (on) or.ink else or.ink2, fontWeight = if (on) FontWeight.Bold else FontWeight.Normal)
                }
            }
        }
    }
}

/** 被状态机拒绝的操作说一句原因，3 秒后消失 */
@Composable
private fun NoticeBar(modifier: Modifier) {
    val n by uiNotice.collectAsStateWithLifecycle()
    LaunchedEffect(n) { if (n != null) { delay(3_000); clearNotice() } }
    n?.let { Snackbar(modifier.padding(horizontal = 16.dp), containerColor = or.strong, contentColor = or.onStrong) { Text(it) } }
}
