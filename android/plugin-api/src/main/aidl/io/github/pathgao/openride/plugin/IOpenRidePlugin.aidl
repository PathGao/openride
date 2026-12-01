package io.github.pathgao.openride.plugin;

import io.github.pathgao.openride.plugin.IOpenRidePluginListener;
import io.github.pathgao.openride.plugin.PluginAlert;
import io.github.pathgao.openride.plugin.PluginField;

/**
 * openride App 给第三方程序的插件接口（ANDROID 第 11 节），草案 v1。只加不改：新方法加在末尾，旧的不删不改签名。
 * 绑定：Intent action "io.github.pathgao.openride.PLUGIN"，包名 io.github.pathgao.openride。
 * 来源（source_id）由 App 按调用方 UID 查包名填，不信任调用方自报。用户在 App 的插件页允许之前，所有调用都按 UNSUPPORTED 处理。
 */
interface IOpenRidePlugin {
    const int API_VERSION = 1;

    /** alert 的立即返回值，只是 App 侧的判断；码表的最终回复见监听器 onAlertResult */
    const int ALERT_QUEUED = 0;
    const int ALERT_RATE_LIMITED = 1;
    const int ALERT_UNSUPPORTED = 2;

    int apiVersion();

    /** 对应 CustomFields。码表没连上或没声明自定义数据格时直接丢弃，不缓存（数据格靠 ttl 过期） */
    void putFields(in List<PluginField> fields);

    /** 对应 Alert。立即返回，不等 BLE 往返 */
    int alert(in PluginAlert alert);

    void dismissAlert(int alertId);

    /**
     * 订阅连接状态、提醒结果和配件联动事件。rideEventMask 的第 n 位对应 RideEventType 编号 n，
     * 如只要转向和来车：(1 << 1) | (1 << 3)。0 表示不要事件。同一个监听器再注册为替换掩码。
     */
    void registerListener(IOpenRidePluginListener listener, int rideEventMask);

    void unregisterListener(IOpenRidePluginListener listener);
}
