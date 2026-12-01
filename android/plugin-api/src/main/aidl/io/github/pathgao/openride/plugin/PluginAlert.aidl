package io.github.pathgao.openride.plugin;

/** 对应 ext.proto 的 Alert。level、sound 取 AlertLevel、SoundPattern 的编号。 */
parcelable PluginAlert {
    /** 插件内唯一；同 id 再发为替换 */
    int alertId;
    String title;
    String text;
    int level;
    int sound;
    /** 0 = 默认 5 秒；URGENT 忽略 */
    int displayS;
}
