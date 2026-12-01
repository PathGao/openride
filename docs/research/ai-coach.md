# AI 骑行教练插件调研

调研日期 2026-11-30。对应 ROADMAP 第 11 项「AI 骑行教练」三层：①码表端实时公式，②手机端个人化，③LLM 骑前骑后。本文不改 ROADMAP.md。

核实状态：

- **A**：读到官方文档、论文原文/摘要或开源源码原文。
- **B**：二手来源（评测、论坛、搜索摘要），或论文只读到别处引用。
- **C**：没找到公开资料。表里写「未公开」或「未找到」。
- **D**：本文推导或工程判断，没有出处，实现前要验证。

## 结论

1. **竞品的实时功能全部是确定性公式，没有一家在码表上跑机器学习。** 能查到算法的（ClimbPro 爬坡评分、Xert MPA、W'bal、Power Guide 的输入）都是物理或生理模型。叫 AI 的功能都在手机或云端：Garmin Connect+ Active Intelligence、TrainerRoad AI FTP Detection、COROS MCP 网关、行者辰 Pro「AI 小行星运动分析」。Garmin 的 Stamina、Training Readiness 用 Firstbeat 引擎，公式未公开。
2. **国产码表（行者、迹驰、迈金）公开资料只到「爬坡规划」这一层**，没找到训练负荷、体能、配速建议类功能的说明。这是 openride 能拉开差距的地方。
3. **码表端第一版只需要两样数学：差分式 W'bal（每秒一次加减法）和骑行功率方程。** 这两样都有论文和开源实现（GoldenCheetah）可对照。配速优化用「手机端或载入路线时离线算计划，码表端按 W'bal 偏差修正」两段式，不在码表上解最优控制。
4. **CP/W' 从历史功率曲线拟合即可，不必专门测试。** 要求最近数据里有 3 段以上最大努力，时长分布在约 3～15 分钟之间；只用 10 分钟以下的点会高估 CP。
5. **个人化小模型最值得做的是「功率→心率」一阶动力学模型**（参数个位数，几次骑行就能拟合），用来发现心率漂移。耗竭时间预测直接用 CP/W' 模型，不需要 ML。Banister 冲动-响应模型参数病态，CTL/ATL/TSB 只作描述，不作预测。
6. **LLM 只做文字层**：骑前把计划说清楚、骑后解读数字。数字由确定性代码算，LLM 只读结果，输出走结构校验。系统综述发现 LLM 运动建议安全问题常见。
7. **国内地图高程有偏移，Garmin 在国内的自动 ClimbPro 几乎不可用**（B，少数派用户文章）。openride 的「前方坡度剖面」必须保证高程数据来源可靠，这是配速和爬坡功能的前提。

## 一、竞品功能

### 1.1 码表端（实时）

| # | 品牌·功能 | 做什么 | 实时/离线 | 需要的传感器/数据 | 已知算法 | 核实 | 来源 |
|---|---|---|---|---|---|---|---|
| C1 | Garmin ClimbPro | 沿已载入路线识别显著爬坡，坡上自动弹出剩余距离、剩余平均坡度、当前坡度、剩余爬升；骑后看分段 | 实时（路线预处理） | 路线 + 高程；GPS；气压计 | 爬坡评分 = 长度(m) × 平均坡度(%)，按分数选坡、分级 | A（论坛置顶 PDF，基于 3.55 版固件） | [Garmin 手册](https://www8.garmin.com/manuals/webhelp/edge830/EN-US/GUID-EBAEC138-B55A-4730-8C10-DF21A40302A9.html)，[Understanding ClimbPro PDF](https://forums.garmin.com/cfs-file/__key/communityserver-discussions-components-files/431/Understanding-ClimbPro-on-the-Edge.pdf) |
| C2 | Garmin Real-Time Stamina | 显示 Stamina 0~100%、Potential Stamina、按当前强度还能骑多久/多远。Potential 只算一般疲劳，Stamina 另算阈值以上的高强度消耗 | 实时 | 心率 + 功率（骑行）；VO2max 估计；最大心率设置；上次运动的残余疲劳 | Firstbeat 引擎，公式未公开 | A（官方博客、手册） | [Garmin 博客](https://www.garmin.com/en-US/blog/outdoor/introducing-the-garmin-real-time-stamina-feature)，[Edge 850 手册](https://www8.garmin.com/manuals-apac/webhelp/edge850/EN-SG/GUID-BCF39F0D-4CBC-4D32-80E7-A3B30F8E4751-8998.html) |
| C3 | Garmin Power Guide | 按路线给每段目标功率。主设置是「努力程度」，骑行中可调。目标是按能力骑完，不是追目标时间 | 骑前生成，骑中执行 | 功率计（必须）；已存路线；FTP；骑姿、装备重量 | 输入为 FTP + 路线高程 + 预计完成时间，模型未公开。2025-11 起加入 Real-Time Stamina、风、高原适应 | A（手册）；新版为 B | [Edge 1050 手册](https://www8.garmin.com/manuals-apac/webhelp/edge1050/EN-SG/GUID-5E6327A9-B528-4000-825C-924D835A14B5-8016.html)，[BikeRadar 2025-11](https://www.bikeradar.com/news/garmin-software-updates-november-2025) |
| C4 | Garmin 补给提醒（Edge 1050/850/550） | 提醒喝水、进食 | 实时 | 当前体能、路线需求、温度、湿度；仅在用 Power Guide 或跟课时生效 | 未公开 | B | [Garmin Edge 550/850 发布](https://www.garmin.com/en-NZ/blog/garmin-introduces-edge-550-and-850-its-brightest-and-smartest-compact-cycling-computers/)，[BikeRadar](https://www.bikeradar.com/news/garmin-software-updates-november-2025) |
| C5 | Wahoo Summit Segments / Freeride | 有路线时列出前方爬坡；Freeride 无路线时用板载地图和高程扫描前方道路。坡度按 10 m 分段着色；转上新坡会自动延长 | 实时 | 地图 + 高程；GPS | 旧阈值 500 m 且平均 3%，后放宽到更短更陡的坡；可选全部/中大/仅大坡 | A（Wahoo 支持页） | [Summit Segments](https://support.wahoofitness.com/hc/en-us/articles/8342425823250)，[Summit Freeride](https://support.wahoofitness.com/hc/en-us/articles/11086359690770) |
| C6 | Hammerhead Karoo Climber | 按 100 m 分段着色的爬坡剖面；Predictive Path 无路线也能预判前方坡 | 实时 | 地图 + 高程 | 默认阈值长度 > 400 m 且坡度 > 3%，灵敏度可调 | A/B | [Hammerhead 支持页](https://support.hammerhead.io/hc/en-us/articles/25602163627163-Karoo-OS-CLIMBER)，[DC Rainmaker 2022](https://www.dcrainmaker.com/2022/03/hammerhead-updated-climbr-functionality-no-longer-requires-route.html) |
| C7 | Hammerhead Karoo Insights | 没找到名为 Insights 的功能。找到的骑后分析只有 Dashboard 骑行回顾和 SRAM AXS Web（变速、胎压分析）。补给类实时数据靠第三方扩展（hDrop 汗液、Enhance-d 血糖） | — | — | — | C | [CyclingNews](https://www.cyclingnews.com/features/sram-axs-web-new-data-fields-and-the-future-of-the-hammerhead-karoo)，[hDrop 扩展](https://hdroptech.com/hdrop-integration-with-hammerhead-extensions-bringing-real-time-hydration-monitoring-to-cyclists/) |
| C8 | 迈金 C606 ClimbPro（固件 1.7） | 已载入路线的当前坡着色剖面，地图上标箭头；1.953 起支持坡中进入 | 实时 | 路线 + 高程 | 未公开 | B | [the5krunner 2025-08](https://the5krunner.com/2025/08/16/magene-c606-budget-bike-computer-gets-climbpro-and-more-in-big-feature-bump/)，[the5krunner 2026-01](https://the5krunner.com/2026/01/05/magene-c606-c506-firmware-update-v1-953/) |
| C9 | 迹驰 BiNavi Ultra iClimb 4.0 | 无路线时实时识别爬坡，显示坡度、距离、剩余爬升，支持中途进入 | 实时 | 地图 + 高程 | 未公开。全文无 AI 字样 | B（凤凰网 2026-09-28） | [凤凰科技](https://tech.ifeng.com/c/8wmexHOGA52) |
| C10 | 行者 辰 / 辰+ / 辰二代 | 路书导航、爬坡规划、返航；辰二代固件加了匀速和坡度表盘 | 实时 | 路线 + 高程 | 未公开 | B | [搜狐 辰发布 2022](https://www.sohu.com/a/550844830_275055)，[骑行家 辰+ 2023](http://www.cyclingchina.net/site/html/2023/new_product_0505/8361.html)，[什么值得买 辰二代](https://post.smzdm.com/p/arzdq00x/) |
| C11 | 行者 辰 Pro「AI 小行星运动分析」 | 发布稿只列名字，没说做什么、在手机还是码表上跑 | 未知 | 未知 | 未公开 | C | [搜狐 2026-05-05](https://www.sohu.com/a/1018612372_402114) |
| C12 | 行者 NAV | 导航、骑行/室内两种模式，可连心率、踏频、功率；无训练类功能说明 | — | — | — | B | [XOSS NAV 手册](https://www.xoss.co/static/manuals/XOSS_NAV_UserManual_EN.pdf)，[帮助中心](https://help.xoss.co/hc/support/en/categories/xoss-navnav) |
| C13 | COROS DURA / DURA 2 Solar | EvoLab 训练负荷、Base Fitness、Load Impact、负荷建议、恢复计时、区间告警；DURA 2 Solar 有语音控制和 MCP 网关（把数据交给 ChatGPT/Claude） | 负荷类离线；告警实时 | 心率；有功率且做过 FTP 评估后用功率 | Training Load 用时长×强度；Base Fitness 约为 6 周负荷，公式未公开。MCP 初版只读，不含骑行功率 | A（COROS 支持页）/B | [COROS EvoLab](https://support.coros.com/hc/en-us/articles/26485283220884-EvoLab)，[CyclingWeekly DURA 2 Solar 2026-10](https://www.cyclingweekly.com/products/coros-announces-sun-powered-dura-2-solar-bike-computer-featuring-voice-control-and-integrated-ai-capabilities)，[the5krunner MCP](https://the5krunner.com/2026/05/13/coros-mcp-ai-data/) |
| C14 | Xert 实时 MPA（码表数据字段/App） | MPA = 此刻能输出的最大功率，从 Peak Power 往下掉，最低到 Threshold Power；功率碰到 MPA 即「失败点」 | 实时 | 功率；Xert 的 Fitness Signature（PP、HIE、TP） | 三参数模型，HIE 类似 W'。完整公式未公开，概念公开 | A（Xert 帮助中心） | [Xert 帮助中心](https://baronbiosys.zendesk.com/hc/en-us/articles/43624273234445) |

### 1.2 手机端/云端（离线）

| # | 品牌·功能 | 做什么 | 需要的数据 | 已知算法 | 核实 | 来源 |
|---|---|---|---|---|---|---|
| P1 | Garmin Training Readiness | 每天给 poor～prime 等级 | 急性负荷、HRV 状态、睡眠历史、压力历史 | Firstbeat，权重未公开 | A（Garmin 博客） | [Garmin 博客](https://www.garmin.com/en-MY/blog/fitness/new-features-on-garmin-smartwatches-help-to-maximize-your-training/) |
| P2 | Garmin HRV 状态 | 夜间腕部 HRV 的 7 天均值与个人基线比，给 Balanced/Unbalanced/Low/Poor | 夜间腕部心率（胸带不参与）；至少 3 周基线 | 7 天均值 vs 基线范围；指标细节未公开 | A（手册） | [Garmin 手册](https://www8.garmin.com/manuals/webhelp/GUID-607F08F6-33FC-40BF-9727-84E54043D82D/EN-US/GUID-9282196F-D969-404D-B678-F48A13D8D0CB.html)，[the5krunner](https://the5krunner.com/garmin-features/physiology/hrv-status/) |
| P3 | Garmin Body Battery | 全天体力值，由心率变化反映的交感/副交感平衡推算 | 全天心率/HRV、睡眠、活动 | Firstbeat，未公开 | B | [Garmin 博客（泰文）](https://www.garmin.com/th-TH/blog/general/lifestyle-and-body-battery/) |
| P4 | Garmin Daily Suggested Workouts | 每天早上推荐训练类型和目标强度 | Training Readiness、Training Status、Load Focus（有氧基础/节奏/高强度分布）、睡眠、HRV | Firstbeat 有氧体能模型，未公开；无独立验证研究 | B | [Garmin 博客](https://www.garmin.com/en-GB/blog/?p=7551)，[the5krunner](https://the5krunner.com/garmin-features/training/daily-suggested-workouts/) |
| P5 | Garmin Coach（骑行） | 免费自适应计划，按路线需求、训练和恢复调整 | 训练记录、恢复数据 | 未公开 | B | [Garmin Edge 550/850 发布](https://www.garmin.com/en-NZ/blog/garmin-introduces-edge-550-and-850-its-brightest-and-smartest-compact-cycling-computers/) |
| P6 | Garmin Connect+ Active Intelligence | 付费层，AI 生成的个性化洞察和建议，后加营养 | 健康与活动数据 | 未公开；评测称多为已有分析的复述 | A/B | [Garmin 手册](https://www8.garmin.com/manuals/webhelp/GUID-D3BE589F-1A6C-4B6F-9ABC-07DB9AA6C739/EN-US/GUID-476303CC-9A30-4D97-B3E2-978EAE76647B.html)，[Android Central](https://www.androidcentral.com/wearables/garmin/garmin-connect-plus-in-depth-hands-on-much-more-than-an-ai-unfortunately) |
| P7 | Wahoo SYSTM 4DP | 四维功率画像 NM（神经肌肉）、AC（无氧能力）、MAP（最大有氧功率）、FTP，按画像缩放课程强度 | Full Frontal 1 小时测试或 Half Monty 坡道测试 | 测试协议公开；MAP 似被限制在 FTP 的约 142% 以内（论坛用户报告） | A/B | [Wahoo 4DP 支持页](https://support.wahoofitness.com/hc/en-us/articles/360021387420) |
| P8 | Wahoo My Readiness（2026-11） | 综合恢复反应、训练能力、心理能力给当日准备度 | Oura 的 HRV、静息心率、睡眠 + Wahoo 训练历史；不用 Oura 自己的 Readiness 分 | 未公开 | B | [bike-magazin](https://www.bike-magazin.de/en/training/fitness/new-training-management-system-wahoo-launches-my-readiness-here-s-what-it-s-all-about/)，[Bicycle Retailer](https://bicycleretailer.com/announcements/2026/11/17/wahoo-launches-my-readiness-readiness-state-understands-your-training) |
| P9 | TrainingPeaks PMC / WKO5 | CTL/ATL/TSB；WKO5 的 mFTP、FRC（FTP 以上可做的功）、Pmax、TTE（mFTP 能维持多久）、iLevels 个性化区间 | 近 90 天功率 | NP/TSS 公开；WKO5 功率-时长模型公开概念，细节未公开。没找到 TrainingPeaks 原生 AI 功能 | A/B | [TP 术语表](https://help.trainingpeaks.com/hc/en-us/articles/115001271712-Glossary)，[TTE 介绍](https://www.trainingpeaks.com/blog/introduction-of-the-new-time-to-exhaustion-metric-in-wko4/) |
| P10 | intervals.icu | eFTP（每次骑行从 ≥180 s 的最大努力估）；功率曲线可选 Morton 3P、Monod & Scherrer 拟合；W'bal；健康数据 | 功率历史 | 默认用预设曲线族（来自 FastFitness.Tips 数据），选 Morton 3P 则自拟合；推荐 5 s、3–5 min、≥12 min 三个最大努力 | B（开发者论坛） | [功率曲线](https://www.intervals.icu/features/power-curve/)，[论坛 Power model](https://forum.intervals.icu/t/power-model-now-complete/1680) |
| P11 | Xert XSS / 训练负荷 | XSS 按每秒相对 MPA 计算（阈值功率 1 小时 = 100）；分 Low/High/Peak 三个能量系统；训练负荷是日 XSS 的指数加权平均 | 功率 | 概念公开，完整公式未公开 | A | [Xert 帮助中心](https://baronbiosys.zendesk.com/hc/en-us/articles/43624273234445) |
| P12 | JOIN | 计划每天按课程数据、RPE（主观用力评分）、每日准备度、可用时间调整；可接 Oura Readiness | 功率、RPE、Oura | 未公开 | B（官方营销） | [How JOIN works](https://join.cc/how-join-works/)，[Oura 接入](https://join.cc/cycling-tips/your-oura-readiness-score-now-shapes-your-join-training) |
| P13 | TrainerRoad Adaptive Training | 每个区间 1–10 的 Progression Level；课程有 Workout Level；按完成情况和课后问卷升降并替换后续课程 | 功率（对比处方）、课后问卷、训练历史 | 机器学习，模型未公开 | A（支持页） | [Adaptive Training Overview](https://support.trainerroad.com/hc/en-us/articles/4404060687387-Adaptive-Training-Overview) |
| P14 | TrainerRoad AI FTP Detection | 不做测试，从所有带功率的骑行估 FTP，每 28 天 | 功率历史（或 10 次室内课） | 自建模型，称用 2.5 亿次训练数据训练；准确度为自家宣传 | A（支持页）/ 模型 C | [How to Use AI FTP Detection](https://support.trainerroad.com/hc/en-us/articles/4415864080155-How-to-Use-AI-FTP-Detection) |
| P15 | 行者 App / 迹驰 App | 记录、轨迹、功率数据、路书、训练课程。没找到 AI 或大模型功能 | — | — | C | [行者 App Store](https://apps.apple.com/us/app/id779325629)，[迹驰 App Store](https://apps.apple.com/cn/app/id999260402) |

## 二、算法清单

### 2.1 临界功率与 W'bal

CP（Critical Power，临界功率）是能长时间维持的功率上限。W'（读作 W prime）是 CP 以上可用的有限做功量，单位 J。W'bal 是骑行中 W' 的余额。

| # | 方法 | 公式 | 码表可用性 | 核实 | 出处 |
|---|---|---|---|---|---|
| W1 | Skiba 2012 积分式 | W'bal(t) = W' − ∫₀ᵗ W'exp(u)·e^(−(t−u)/τ) du；τ = 546·e^(−0.01·D_CP) + 316（s）；D_CP = CP − 低于 CP 时的平均功率 | 差。D_CP 要用全程低于 CP 段的均值，实时只能用滑动均值近似；积分每秒要更新整段 | A（公式见 Chorley 2022 转引 + GoldenCheetah 源码） | Skiba PF 等, *Med Sci Sports Exerc* 2012;44:1526–1532, [PubMed](https://pubmed.ncbi.nlm.nih.gov/22382171/) |
| W2 | 差分式（Froncioni/Clarke 写法，对应 Skiba 2015） | 每秒：P ≥ CP 时 W ← W − (P − CP)；P < CP 时 W ← W + (CP − P)·(W' − W)/W' | **最好**。O(1)、因果、只存一个状态量 | A（GoldenCheetah `WPrime.cpp` 源码原文） | Skiba PF 等, *Eur J Appl Physiol* 2015;115:703–713, [doi](https://doi.org/10.1007/s00421-014-3050-3)；[GoldenCheetah 源码](https://github.com/GoldenCheetah/GoldenCheetah/blob/master/src/Metrics/WPrime.cpp) |
| W3 | Bartram 2018 精英修正 | τ = 2287.2 × D_CP^(−0.688)（R² = 0.433）。结论：Skiba 模型低估精英车手的 W' 恢复速度 | 同 W1，换 τ | A（摘要） | Bartram JC 等, *Int J Sports Physiol Perform* 2018;13:724–728, [ACU](https://acuresearchbank.acu.edu.au/item/8vzvy/accuracy-of-w-recovery-kinetics-in-high-performance-cyclists-modeling-intermittent-work-capacity) |
| W4 | Chorley 双指数恢复 | %W'rec = FC_amp·(1 − e^(−t/τ_FC)) + (100 − FC_amp)·(1 − e^(−t/τ_SC))。τ 个体差异大，应个人测定 | 可做，参数要个人测 | A | Chorley A 等, *Eur J Appl Physiol* 2022;122:677–689, [PMC](https://pmc.ncbi.nlm.nih.gov/articles/PMC8854279/) |
| W5 | 液压模型 | 称预测间歇恢复优于 W'bal 类模型 | 参数多，第一版不做 | B（只读到标题与引用） | [arXiv 2108.04510](https://arxiv.org/abs/2108.04510) |

已知局限：W'bal 的恢复常数个体差异大（W3、W4），所以「W'bal 剩 0」不等于真的力竭。插件应允许用户调 τ 或恢复系数，并把「W'bal 跌破 0 而用户没力竭」记下来，供手机端反推 W'（D）。

#### CP/W' 参数估计

| # | 模型 | 公式 | 核实 | 出处 |
|---|---|---|---|---|
| F1 | 两参数（Monod & Scherrer） | 功-时间线性：W = CP·t + W'；等价 P = W'/t + CP | B（概念多处转引） | Monod & Scherrer 1965, *Ergonomics*（intervals.icu 可选此模型） |
| F2 | Morton 三参数 | 在 F1 上加 Pmax（瞬时最大功率），修正短时长端：t = W'/(P − CP) − W'/(Pmax − CP) | A（论文存在）/B（公式按通行写法） | Morton RH, *Ergonomics* 1996;39(4):611–619, [PubMed](https://pubmed.ncbi.nlm.nih.gov/8854981/) |
| F3 | 3 分钟全力测试 | 最后 30 s 平均功率 ≈ CP | A（摘要） | Vanhatalo 等 2007，[Aberystwyth](https://research.aber.ac.uk/cy/publications/determination-of-critical-power-using-a-3-min-all-out-cycling-tes/) |

最少需要哪些最大努力：

| 结论 | 核实 | 出处 |
|---|---|---|
| 实验室常用 3～5 次恒功率力竭，时长约 2～15 min | B | [PMC8416884](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC8416884/) |
| 只用 10 min 以下的试次会明显高估 CP，与模型无关 | A（摘要） | Mattioni Maturana 等 2018, [PubMed](https://pubmed.ncbi.nlm.nih.gov/29203319/) |
| 从日常训练/比赛数据取最佳 3、7、12 min 功率算 CP，与实验室 CP 的估计标准误 4.5–5.8% | A（摘要） | Karsten 等, *Eur J Appl Physiol* 2015;115(1), [Winchester PDF](https://winchester.elsevierpure.com/files/1677319/227982_Jobson_CriticalPowerFieldTesting_withstatement.pdf) |
| intervals.icu 建议拟合 Morton 3P 时至少有 5 s、3–5 min、≥12 min 三个最大努力 | B | [intervals.icu 论坛](https://forum.intervals.icu/t/power-model-now-complete/1680) |

实现建议（D）：手机端从最近 42～90 天骑行算 MMP（mean-maximal power，各时长最大平均功率）曲线；取 2～20 min 区间的点做 F1 线性回归，若有 ≤15 s 的冲刺点再拟合 F2 得 Pmax。拟合前检查：至少 3 个点、最长点 ≥ 10 min、点的日期都在窗口内。不满足时输出「置信度低」，不推送给码表或推送旧值。

### 2.2 FTP、NP/IF/TSS、CTL/ATL/TSB

| # | 指标 | 算法 | 核实 | 出处 |
|---|---|---|---|---|
| T1 | FTP（功能阈值功率） | 常用估法：20 min 最大平均功率 × 0.95；intervals.icu eFTP 把这条推广到约 3～30 min 的最大努力；WKO5 mFTP 由 90 天功率-时长模型得出 | B | [intervals.icu 讨论](https://www.trainerroad.com/forum/t/intervals-icu-eftp/36899/15)，[TP 术语表](https://help.trainingpeaks.com/hc/en-us/articles/115001271712-Glossary) |
| T2 | NP（标准化功率） | 1 Hz 功率做 30 s 滑动平均，取 4 次方，求均值，开 4 次方根。10 min 以下的 NP 不可靠 | A（GoldenCheetah `Coggan.cpp` 源码；TP 帮助页） | [源码](https://github.com/GoldenCheetah/GoldenCheetah/blob/master/src/Metrics/Coggan.cpp)，[TP NP](https://help.trainingpeaks.com/hc/en-us/articles/204071804-Normalized-Power) |
| T3 | IF、TSS | IF = NP/FTP；TSS = 秒数 × NP × IF /(FTP × 3600) × 100 = IF² × 小时 × 100 | A | [TrainingPeaks](https://www.trainingpeaks.com/learn/articles/normalized-power-intensity-factor-training-stress/) |
| T4 | CTL/ATL/TSB | 指数加权：CTL_d = CTL_{d−1}·e^(−1/42) + TSS_d·(1 − e^(−1/42))；ATL 同式取 7 天；TSB = CTL − ATL | A（GoldenCheetah `PMCData.cpp` 默认 42/7 天，衰减系数 exp(−1/天数)） | [源码](https://github.com/GoldenCheetah/GoldenCheetah/blob/master/src/Metrics/PMCData.cpp) |
| T5 | Banister 冲动-响应模型 | 表现 p(t) = p₀ + k₁Σw(s)e^(−(t−s)/τ₁) − k₂Σw(s)e^(−(t−s)/τ₂)。CTL/ATL 是它去掉 k₁、k₂ 后的特例 | B（原式通行写法） | Banister 1975 |
| T6 | Banister 的局限 | 9 名精英游泳运动员一季数据：拟合 R² 0.79，但关键参数 95% 置信区间很宽，部分参数高度相关、无法解释；需要频繁的最大表现测试 | A（摘要） | Hellard 等, *J Sports Sci* 2006;24(5):509–520, [HAL](https://www.hal.inserm.fr/inserm-00149782) |

结论（D）：CTL/ATL/TSB 当描述量展示，不拿 Banister 去预测某天的成绩。没有功率时 TSS 可用心率 TRIMP 代替，但两者不可混算同一条 CTL 曲线。

### 2.3 骑行功率方程与配速

**功率方程**（Martin 1998 模型的常用简化，D 为整理，结构见出处）：

```
P_crank = [ v·( m·g·Crr·cosθ + m·g·sinθ + ½·ρ·CdA·(v + v_w)² ) + m·a·v ] / η

m   人+车总质量 (kg)          θ   坡度角，sinθ ≈ 坡度 (小坡度)
Crr 滚阻系数                   CdA 风阻面积 (m²)
v   对地速度 (m/s)             v_w 迎面风速 (m/s，顺风为负)
a   加速度                     η   传动效率 (约 0.97–0.98)
ρ   空气密度 = p/(287.05·T)，p 由气压计或海拔推，T 开尔文
```

| # | 结论 | 核实 | 出处 |
|---|---|---|---|
| M1 | 该类模型实测功率与模型 R² = 0.97，标准误 2.7 W | A（摘要） | Martin JC 等, *J Appl Biomech* 1998;14(3):276–291, [Utah](https://collections.lib.utah.edu/ark:/87278/s6jd5f71) |
| M2 | CdA、Crr 可用「虚拟高程」法（Chung 法）从带功率、速度、海拔的骑行反推；需要校准好的功率计和独立速度传感器 | B | [Silca 指南](https://silca.cc/blogs/silca/chunging-with-robert-chung)，[Heine 的批评](https://www.renehersecycles.com/?p=249106) |

**可变功率配速研究**：

| # | 结论 | 核实 | 出处 |
|---|---|---|---|
| V1 | 最优策略是功率随坡度和风同向变化（上坡、逆风多出力）；±10% 变化在丘陵/有风场景模拟省 126 s / 51 s | B（摘要转引） | Swain 1997, *Med Sci Sports Exerc* 29(8) |
| V2 | 更新的模型：289 W 车手 40 km、10% 功率变化省约 26 s | A（摘要） | Atkinson, Peacock, Passfield 2007, *J Sports Sci*, [PubMed](https://pubmed.ncbi.nlm.nih.gov/17497402/) |
| V3 | 实地起伏路线：可变功率比匀功率快 12±8 s（2.9%）；功率变化与坡度不同步反而有害，坡越陡越明显 | B | Cangley 等 2011, *Int J Sports Med* 32(2):132–136, [Thieme](https://thieme-connect.de/products/ejournals/html/10.1055/s-0030-1268440) |
| V4 | 带 W' 耗竭/恢复动态的最小时间最优控制：最优功率只有四种模式（全力、滑行、骑在 CP、保持匀速）；用动态规划（DP）数值求解；实地试点跟随实时建议快 3% | A（摘要） | Ashtiani 等, [arXiv 2007.11393](https://arxiv.org/abs/2007.11393) |
| V5 | 爬坡个性化配速，后续工作用 MPC（模型预测控制）和 PID 在骑行中更新配速 | A（标题/摘要） | Wolf, Bertschinger, Saupe, icSPORTS 2016, [SciTePress](https://www.scitepress.org/Papers/2016/60800/) |

**码表端可实时算的简化解法**（D，需仿真验证）：

1. **计划在载入路线时算，不在骑行中解。** 路线切成 50～200 m 段，状态 =（段号，W'bal 离散 30～50 档），动作 = 功率档（如 CP 的 60%～150%，20 档）。DP 规模约 500 段 × 50 × 20 = 50 万次功率方程求速度，手机上毫秒级；码表上也可行，但第一版放手机端算、推结果更稳。
2. **骑行中只做修正。** 目标功率 = 计划功率 + k ×（实际 W'bal − 计划 W'bal）/ 剩余爬坡时间，再夹到 [0.5·CP, 由当前 W'bal 能撑到坡顶的上限]。坡顶前 W'bal 预测低于阈值就降目标。
3. **没有路线时的退化版**：只用当前坡度，目标功率 = P̄·(1 + α·(坡度 − 平均坡度))，α 由用户调，上限受 W'bal 约束。依据是 V1/V3 的「功率与坡度同向」。

### 2.4 疲劳与恢复

| # | 方法 | 怎么用 | 核实 | 出处 |
|---|---|---|---|---|
| R1 | HRV：lnRMSSD（相邻心跳间期差的均方根取自然对数） | 每天晨起或夜间测；看 7 天滚动均值，不看单日值。精英运动员非功能性过度训练前，7 天均值持续下降 | A（摘要） | Plews 等, *Eur J Appl Physiol* 2012, [PDF](https://link.springer.com/content/pdf/10.1007%2Fs00421-012-2354-4.pdf) |
| R2 | HRV 指导训练 | 17 名训练有素车手 8 周：HRV 组按当日 HRV 决定高/低强度，峰值功率 +5.1%、40 min 计时 +7.3%；但组间差异不显著 | A（摘要）；判定规则细节未从原文核实 | Javaloyes 等, *IJSPP* 2019, [PubMed](https://pubmed.ncbi.nlm.nih.gov/29809080/) |
| R3 | HRV 状态的工业做法 | 7 天均值落在个人基线范围内为正常；基线至少 3 周；偏高也可能是过度训练信号 | A | 见 P2 |
| R4 | 静息心率、睡眠 | Garmin、Wahoo、JOIN 都把它们当准备度输入，权重均未公开。没找到公认的静息心率阈值 | C | 见 P1、P8、P12 |
| R5 | 有氧解耦 Pa:HR | EF（效率因子）= NP 或平均功率 / 平均心率；解耦 = (EF前半 − EF后半)/EF前半。< 5% 有氧耐力好，5–10% 有限制或疲劳，> 10% 多半超过有氧阈；20 min 以下不可靠；脱水也会造成解耦 | A（TP 帮助页） | [TP 帮助页](https://help.trainingpeaks.com/hc/en-us/articles/204071724-Aerobic-Decoupling-and-Efficiency-Factor)，[TP 文章](https://www.trainingpeaks.com/learn/articles/aerobic-endurance-and-decoupling/) |

当日建议的组合方式（D）：HRV 7 天均值、静息心率、睡眠时长各自与个人 30～60 天基线比，落在基线外的项数 + TSB 区间，查一张规则表得出绿/黄/红和推荐强度上限。规则表公开、用户可改。不做加权打分黑盒。

### 2.5 踏频建议

| # | 结论 | 核实 | 出处 |
|---|---|---|---|
| K1 | 最省氧踏频随功率升高而升高 | A（摘要） | Foss & Hallén, *Eur J Appl Physiol* 2004;92:443–451, [PubMed](https://pubmed.ncbi.nlm.nih.gov/15232702/) |
| K2 | 职业车手大环赛实测：爬坡平均 71 rpm，平路赛段 89 rpm，个人计时 92 rpm | A（摘要） | Lucía 等, *Med Sci Sports Exerc* 2001;33(8):1361–1366, [PubMed](https://pubmed.ncbi.nlm.nih.gov/11474339/) |
| K3 | 低到中等强度时，自由选择的踏频明显高于最省能踏频；高强度时自由选择的踏频本身就接近省能 | B | Hansen 综述，[Aalborg 论文](https://vbn.aau.dk/ws/files/232556449/Thesis_eah4_submitted.pdf) |
| K4 | 刻意低踏频训练没有明确收益 | B | *IJSPP* 2017 系统综述, [PubMed](https://pubmed.ncbi.nlm.nih.gov/28095074/) |

结论（D）：没有证据支持给所有人一个固定目标踏频。踏频提醒只做「离群」：例如坡上踏频持续低于用户设定下限（默认 60 rpm）且功率高于 CP，提示换轻档。阈值用户可改。

### 2.6 个人化小模型

| # | 问题 | 方法 | 数据量 | 模型大小 | 已有工作 | 适合本地 | 核实 |
|---|---|---|---|---|---|---|---|
| L1 | 功率→心率预测 | 一阶动力学：dHR/dt = (HR_ss(P, cad) − HR)/τ，HR_ss 对功率线性或加踏频项 | 推测几次含强度变化的骑行即可（D） | 个位数参数 | Mazzoleni 等 2016（功率 + 踏频比只用功率准）；Jumbo-Visma 三名车手个人模型解释方差 0.86 | 是。用途：心率高于预测 → 疲劳、热、脱水提醒；心率带掉线时补值 | A（摘要）[Springer](https://link.springer.com/10.1007/s12283-015-0193-3)，[Leiden](https://scholarlypublications.universiteitleiden.nl/access/item%3A3512192/download) |
| L2 | 功率→心率（序列模型） | LSTM | 未公开 | 未公开 | Hilmkil 等 2018，职业车手数据 | 数据少时不如 L1 | A（摘要）[arXiv 1808.00198](https://arxiv.org/abs/1808.00198) |
| L3 | 耗竭时间预测 | 直接用 CP/W'/W'bal：t = W'bal/(P − CP) | 同 2.1 | 2～3 参数 | Garmin Stamina 同类功能，算法未公开 | 是，不需要 ML | D |
| L4 | 路线用时预测 | 路线特征 + 训练负荷的回归 | 单人 N-of-1 | 小 | 预印本：MAE 6.6 min，R² 0.922 | 是 | B（本科作者预印本，未评审）[arXiv 2601.00604](https://arxiv.org/abs/2601.00604) |
| L5 | CdA/Crr 个人化 | 虚拟高程回归 | 平路往返、无风骑行若干 | 2 参数 | GoldenCheetah Aerolab | 是 | B（M2） |
| L6 | 无测试 FTP | 群体数据训练 | TrainerRoad 称 2.5 亿次训练 | 未公开 | TrainerRoad AI FTP Detection | 否。本地用 2.1 的 CP 拟合代替 | A（支持页） |
| L7 | 次日表现/准备度 | Banister 或回归 | 需要频繁最大表现测试 | 4～5 参数，但病态 | Hellard 2006 | 不建议 | A（T6） |

数据量和大小一列除已标出处外均为 D。

### 2.7 LLM 适合的环节与风险

| # | 环节 | 适合度 | 做法（D） |
|---|---|---|---|
| G1 | 骑后解读 | 适合 | 输入是确定性代码算好的摘要 JSON（NP、TSS、W'bal 最低点、解耦、爬坡分段），LLM 只写解释 |
| G2 | 骑前计划说明 | 适合 | 把手机端算出的配速计划和准备度翻译成人话 |
| G3 | 用户意图 → 结构化课程 | 可以 | 输出必须过 JSON Schema 校验，功率目标夹在 CP 的安全范围内 |
| G4 | 实时建议 | 不适合 | 延迟、离线、功耗都不允许；ROADMAP 已定不进实时链路 |
| G5 | 计算数字 | 不适合 | 只能调用确定性工具取数 |

| # | 风险 | 证据 | 核实 |
|---|---|---|---|
| R-L1 | 安全问题常见：24 项研究中 14 项（58%）发现系统性安全缺陷，包括给临床人群推荐禁忌动作 | [Biology of Sport 系统综述](https://www.termedia.pl/The-AI-recommendation-paradox-a-systematic-review-evaluating-the-promise-peril-and-path-forward-for-large-language-models-in-exercise-recommendation,78,57447,1,1.html) | B |
| R-L2 | 同一请求多次输出强度差别大 | [arXiv 2604.19598 预印本](https://arxiv.org/abs/2604.19598) | B |
| R-L3 | 计划质量取决于输入信息量，需要大幅修改才适合个人 | Düking 等（跑步计划），见上综述转引 | B |
| R-L4 | 隐私：健康数据出设备。COROS MCP 初版只读，且不传骑行功率 | [the5krunner](https://the5krunner.com/2026/05/13/coros-mcp-ai-data/) | B |
| R-L5 | 编造数字、把相关当因果 | 工程判断 | D |

## 三、第一版最小功能集

按「价值高、难度低」优先排序。价值和难度为 D。

| 序 | 功能 | 层 | 价值 | 难度 | 理由 |
|---|---|---|---|---|---|
| A1 | W'bal 实时数据格 + 低余额提醒 | 码表 | 高 | 低 | 差分式 O(1)，有开源实现可对照；竞品里只有 Xert/Garmin 类功能 |
| A2 | CP/W'/Pmax/FTP 拟合，推参数到码表 | 手机 | 高 | 低～中 | A1 的前提；不需要专门测试 |
| A3 | 实时 NP/IF/TSS；手机端 CTL/ATL/TSB | 两端 | 中 | 低 | 公式公开，用户熟悉 |
| A4 | 爬坡剖面 + 目标功率区间 + 坡顶 W'bal 预测 | 两端 | 高 | 中～高 | 依赖可靠高程；计划在手机算，码表修正 |
| A5 | 踏频离群提醒 | 码表 | 低～中 | 低 | 只做离群，避免无依据的固定目标 |
| A6 | 骑前准备度（HRV/静息心率/睡眠/TSB 规则表） | 手机 | 中 | 中 | 依赖手机能拿到健康数据 |
| A7 | 骑后解读：有氧解耦、心率漂移（L1）、LLM 文字 | 手机 | 中 | 中 | L1 要先攒数据；LLM 放最后 |

## 四、插件接口数据

### 4.1 码表端插件读的输入

| 数据 | 单位/频率 | 用到的功能 | 备注 |
|---|---|---|---|
| 功率 | W，1 Hz | A1 A3 A4 A5 | 掉线要有「无效」标记，不能填 0（填 0 会让 W'bal 错误恢复） |
| 心率 | bpm，1 Hz | A7（骑后）、L1 | |
| 踏频 | rpm，1 Hz | A5 | |
| 速度 | m/s，1 Hz | A4 | 优先速度传感器，退化用 GPS |
| 当前坡度、海拔 | %、m，1 Hz | A4 A5 | 气压计 + 路线高程融合 |
| 气温、气压 | °C、hPa | A4（空气密度） | |
| 路线位置 | 已骑距离 m、离路线距离 | A4 | |
| 前方坡度剖面 | 距离-高程数组，10～100 m 分辨率，至少到下一坡顶 | A4 | 高程来源要可靠（结论 7） |
| 用户参数 | 体重、车重 kg；CdA m²；Crr；η；CP W；W' J；Pmax W；FTP W；W'bal 恢复模型选择与 τ；踏频下限 | A1～A5 | 手机端推送，带版本号和拟合日期 |
| 配速计划 | 每段：起止距离、目标功率区间、计划 W'bal | A4 | 手机端推送，绑定路线 ID |
| 骑行状态 | 开始/暂停/继续/结束事件 | 全部 | 暂停期间 W'bal 是否恢复要定规则 |
| 插件持久状态 | 少量 KB | A1 A3 | 死机恢复后 W'bal、NP 累积量要能续上 |

### 4.2 码表端插件写的输出

| 输出 | 形式 | 功能 |
|---|---|---|
| 数据格 | 名称、数值、单位（与 ROADMAP 手机端「自定义数据格」同构） | W'bal（J 和 %）、NP、IF、TSS、目标功率区间、坡顶 W'bal 预测 |
| 提醒 | 文字 + 提示音（扬声器），带优先级和最短间隔 | W'bal 低、偏离目标功率、踏频离群 |
| 目标功率区间 | 下限/上限 W，供主界面画指示条 | A4 |
| FIT 开发者字段 | 每秒 W'bal、目标功率 | 骑后分析 |
| 骑行摘要 | 结束时一条结构化记录 | 手机端 A2 A3 A7 的输入 |

### 4.3 手机端模块

| 模块 | 输入 | 输出 |
|---|---|---|
| A2 参数拟合 | 最近 42～90 天骑行的 1 Hz 功率（FIT） | CP、W'、Pmax、FTP、置信度、拟合日期、用到的点 |
| A3 负荷 | 每次骑行 TSS（或心率 TRIMP）、日期 | CTL、ATL、TSB 曲线 |
| A4 配速计划 | 路线剖面、用户参数、天气（风、温度）、努力程度 | 分段目标功率、计划 W'bal、预计用时 |
| A6 准备度 | HRV（RMSSD）、静息心率、睡眠时长、TSB | 绿/黄/红、建议强度上限、命中的规则 |
| A7 解读 | 骑行摘要 JSON、上述指标 | 有氧解耦、心率漂移、文字解读（LLM） |

## 没查到或没核实的

- 行者辰 Pro「AI 小行星运动分析」做什么、在哪端运行。
- 迹驰、迈金、行者有没有训练负荷或体能类功能的官方说明。
- Hammerhead「Insights」功能。
- TrainingPeaks 原生 AI 功能。
- Firstbeat Stamina、Training Readiness、Body Battery、Daily Suggested Workouts 的公式。
- Skiba 2015 原文的差分式写法（本文用 GoldenCheetah 源码核实）；Swain 1997 全文；Javaloyes 2019 的 HRV 判定阈值；Monod & Scherrer 1965 原文。
- 一阶心率模型需要几次骑行才能稳定拟合，没找到研究给出数字。
