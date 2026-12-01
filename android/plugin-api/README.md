# openride 插件接口（草案 v1）

第三方安卓程序经 openride App 往码表上发自定义数据格、提醒，并订阅配件联动事件（转向、偏航、来车、刹车、训练区间、换挡建议、记录状态）。规则见 `docs/ANDROID.md` 第 11 节，事件含义见 `docs/PROTOCOL.md` §13.14。

接口在 `src/main/aidl/io/github/pathgao/openride/plugin/`：`IOpenRidePlugin`（调用）、`IOpenRidePluginListener`（回调）、三个 Parcelable。只加不改。

接入：

1. Android 11 起要在自己的 manifest 里声明能看到 openride：

   ```xml
   <queries>
       <intent><action android:name="io.github.pathgao.openride.PLUGIN" /></intent>
   </queries>
   ```

2. `bindService(Intent("io.github.pathgao.openride.PLUGIN").setPackage("io.github.pathgao.openride"), …)`，拿到 `IOpenRidePlugin`。
3. 第一次绑定时 openride 发通知，用户在插件页允许后才转发；之前的调用按 `ALERT_UNSUPPORTED` 处理、数据格丢弃。
4. 要事件就 `registerListener(listener, mask)`，`mask` 第 n 位对应 `RideEventType` 编号 n。

限频和码表一致：每个插件的数据格每秒最多 2 批（每批 8 格），提醒每 5 s 最多 1 条，超了 `alert` 返回 `ALERT_RATE_LIMITED`。

现状（2026-12-01）：只有接口定义，App 里还没有 `PluginService` 实现（ANDROID 1.1 的 M7）。不提供广播 Intent 入口（ANDROID U5）。
