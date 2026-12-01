package io.github.pathgao.openride.hub

import io.github.pathgao.openride.core.nav.RoutePlan
import kotlin.math.sin

/**
 * 演示数据（docs/design/app.md 第 8 节）。RideSync（ANDROID 10.2）、LiveData 仪表、AI 教练、插件、真实算路都还没做，
 * 界面先用这里的数据画出来，页面上标「演示数据」。接入真数据时换掉这里的来源，界面不动。
 */
object DemoData {
    data class Ride(
        val id: String,
        /** 距今几天，0 = 今天 */
        val daysAgo: Int,
        val date: String,
        /** 开始时刻，「2026年11月30日7时」（首页卡片用，用户 2026-12-01 定的格式） */
        val startedAt: String,
        val title: String,
        val distanceKm: Double,
        val movingS: Int,
        val ascentM: Int,
        val avgSpeedKmh: Double,
        val avgHr: Int?,
        val avgPowerW: Int?,
        /** 各区间时间占比（秒），没有心率或功率时为 null */
        val hrZonesS: List<Int>?,
        val powerZonesS: List<Int>?,
        val tss: Int?,
        val coach: String?,
        val strava: Upload,
        val intervals: Upload,
        val onDevice: Boolean,
        val seed: Int,
        /** 手机码表模式记的（F9） */
        val fromPhone: Boolean = false,
    )

    enum class Upload { NOT_LINKED, UPLOADING, DONE, FAILED }

    val rides = listOf(
        Ride("r1", 1, "11 月 30 日 周日 07:42", "2026年11月30日7时", "南山 → 西丽湖", 48.6, 6130, 620, 28.5, 152, 212,
            listOf(480, 1840, 2080, 1220, 510), listOf(610, 1590, 1720, 1100, 610, 380, 120), 96,
            "TSS 96，Z3 偏多。后半程功率比前半程低 9%，下次补给可以提前 20 分钟。", Upload.DONE, Upload.NOT_LINKED, true, 1),
        Ride("r2", 4, "11 月 27 日 周四 19:05", "2026年11月27日19时", "深圳湾夜骑", 31.2, 4210, 85, 26.7, 138, null,
            listOf(900, 2100, 980, 230, 0), null, 52, null, Upload.FAILED, Upload.NOT_LINKED, true, 2),
        Ride("r3", 9, "11 月 22 日 周六 08:10", "2026年11月22日8时", "梧桐山爬坡", 62.4, 10800, 1240, 20.8, null, 198,
            null, listOf(1200, 3000, 3300, 2100, 900, 240, 60), 164, "爬坡段功率很稳，20 分钟最大平均功率 251 W，接近你的 FTP。", Upload.DONE, Upload.NOT_LINKED, false, 3),
        Ride("r4", 15, "11 月 16 日 周日 09:30", "2026年11月16日9时", "通勤", 12.1, 2160, 40, 20.2, null, null, null, null, null, null, Upload.NOT_LINKED, Upload.NOT_LINKED, false, 4, fromPhone = true),
    )

    /** 骑行面板四格：名字、单位、值、区间号（0 = 没有区间） */
    data class Live(val name: String, val unit: String, val value: String, val zone: Int = 0)

    val live = listOf(Live("速度", "km/h", "28.4"), Live("距离", "km", "21.7"), Live("心率", "bpm", "148", 4), Live("功率", "W", "236", 3))

    val places = listOf(
        RoutePlan.Stop("西丽湖", 22.598, 113.953), RoutePlan.Stop("深圳湾公园", 22.515, 113.947),
        RoutePlan.Stop("梧桐山", 22.583, 114.205), RoutePlan.Stop("大梅沙", 22.597, 114.305),
    )
    val waypoint = RoutePlan.Stop("南山公园", 22.522, 113.913)

    /** 示意地图上的路线（0..1 坐标），途经点多一段绕行 */
    fun routePoints(stops: Int) = if (stops > 2)
        listOf(0.2f to 0.95f, 0.3f to 0.8f, 0.3f to 0.56f, 0.45f to 0.45f, 0.63f to 0.56f, 0.63f to 0.24f, 0.93f to 0.1f)
    else listOf(0.2f to 0.95f, 0.3f to 0.8f, 0.3f to 0.56f, 0.63f to 0.56f, 0.63f to 0.24f, 0.93f to 0.1f)


    /** 曲线（演示形状），按距离等分 81 个点：海拔 m */
    fun elevation(seed: Int) = curve { t -> 30f + 120f * (sin(t * 4f + seed) * .5f + .5f) * t + 25f * sin(t * 13f) + 20f }
    /** 心率 bpm */
    fun heartRate(seed: Int) = curve { t -> 148f + 16f * sin(t * 9f + 1 + seed) + 5f * sin(t * 37f) }
    /** 功率 W */
    fun power(seed: Int) = curve { t -> 212f + 70f * sin(t * 15f) * sin(t * 3f + seed) + 25f * sin(t * 51f) }
    /** 列表行的迷你路线形状 */
    fun miniRoute(seed: Int) = (0..20).map { i -> val t = i / 20f; .35f * sin(t * 6.2f + seed) * (if (seed % 2 == 0) .6f else 1f) }
    /** 规划页的海拔剖面 */
    val routeElevation = listOf(20f, 28f, 34f, 30f, 42f, 50f, 46f, 54f, 60f, 56f, 48f, 44f, 50f, 58f, 64f, 60f, 52f, 40f, 36f, 32f)

    private fun curve(f: (Float) -> Float) = (0..80).map { f(it / 80f) }

    val savedRoutes = listOf("西丽湖环线" to "32.4 km · 爬升 410 m", "深圳湾 – 大沙河" to "18.0 km · 爬升 60 m", "梧桐山盘山道" to "41.7 km · 爬升 980 m")
}
