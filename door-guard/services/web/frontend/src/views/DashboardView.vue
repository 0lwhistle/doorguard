<!--
  DashboardView.vue — 概览页：设备状态 + 指标 + 网络 / 实时事件

  数据只来自现有接口：/api/device（版本/运行时长/用户数/记录数/地址/存储/
  NTP）、/api/network、WebSocket 事件。不展示后端没有的"今日通行/识别耗时/
  置信度"等字段。
-->
<script setup>
import { computed, ref } from 'vue'
import { RouterLink } from 'vue-router'
import AppCard from '../components/AppCard.vue'
import AppButton from '../components/AppButton.vue'
import AppIcon from '../components/AppIcon.vue'
import EventFeed from '../components/EventFeed.vue'
import NetworkCard from '../components/NetworkCard.vue'
import StatGrid from '../components/StatGrid.vue'
import { useClock } from '../composables/useClock'
import { triggerNtp } from '../api/ntp'
import { rebootSystem } from '../api/system'
import { setNetwork } from '../api/network'
import { address, device, refreshNetwork, refreshQuiet, storageText } from '../stores/device'
import { clearFeed, events } from '../stores/events'
import { toast } from '../stores/toast'

const clock = useClock()
const ntpBusy = ref(false)
const netBusy = ref(false)
const rebootBusy = ref(false)

const online = computed(() => !!(device.data && device.data.online))
const version = computed(() => (device.data && device.data.version) || '—')
const uptime = computed(() => (device.data && device.data.uptime_text) || '—')

const kpis = computed(() => {
  const d = device.data || {}
  return [
    { key: 'users', label: '在库用户', value: Number(d.users || 0), sub: '设备快照' },
    { key: 'logs', label: '门禁记录', value: Number(d.log_total || 0), sub: '数据库累计' },
    { key: 'events', label: '本次事件', value: Number(events.total || 0), sub: 'WebSocket 实时计数' },
    { key: 'online', label: '在线状态', value: d.online ? '在线' : '离线', animated: false, sub: '设备心跳' },
  ]
})

const ntpText = computed(() => {
  const n = device.data && device.data.ntp
  if (!online.value) return '设备未联网，时间校正不可用'
  if (n && n.ok && n.last_ok_at) return `上次校正成功：${n.last_ok_at}`
  return '尚未校正'
})

async function onNtp() {
  if (ntpBusy.value) return
  ntpBusy.value = true
  try {
    await triggerNtp()
    toast.info('已发起时间校正，结果稍后提示')
  } catch (err) {
    toast.err(err.message)
  } finally {
    /* 服务端异步执行，按钮短暂锁定后放开（结果经 WebSocket 回来） */
    setTimeout(() => {
      ntpBusy.value = false
    }, 1200)
  }
}

/** 应用网络配置：服务端 202 只代表受理，新地址经 WebSocket/重取快照到位 */
async function onApplyNetwork(cfg) {
  if (netBusy.value) return
  netBusy.value = true
  try {
    await setNetwork(cfg)
    toast.info('已受理：配置保存并开始应用' +
      (cfg.mode === 'static' ? '；若地址变化请用新地址重新访问' : ''))
    refreshNetwork()
  } catch (err) {
    toast.err(err.message)
  } finally {
    setTimeout(() => {
      netBusy.value = false
    }, 1500)
  }
}
/** 远程重启：确认后受理；设备约 1s 后断连，重启完成前页面不可用属预期 */
async function onReboot() {
  if (rebootBusy.value) return
  if (!window.confirm('确认重启设备？重启期间门禁与上位机将短暂不可用。')) return
  rebootBusy.value = true
  try {
    await rebootSystem()
    toast.info('已受理：设备正在重启，稍后请刷新页面重新访问')
  } catch (err) {
    toast.err(err.message)
    rebootBusy.value = false
  }
}
</script>

<template>
  <div class="dash">
    <div class="page-head">
      <div>
        <h1 class="page-title">设备概览</h1>
        <p class="page-sub">door-guard 门禁 · RK3576 · 固件 {{ version }}</p>
      </div>
      <div class="page-actions">
        <AppButton variant="ghost" size="sm" icon="refresh" @click="refreshQuiet">刷新</AppButton>
        <AppButton
          variant="danger"
          size="sm"
          icon="power"
          :loading="rebootBusy"
          @click="onReboot"
        >
          重启设备
        </AppButton>
      </div>
    </div>

    <div class="hero">
      <div class="hero-main">
        <div class="hero-kicker">Device status</div>
        <div class="hero-title">
          door-guard 门禁
          <span class="hero-pill" :class="online ? 'hero-pill--on' : 'hero-pill--off'">
            <i aria-hidden="true"></i>{{ online ? '在线' : '离线' }}
          </span>
        </div>
        <div class="hero-meta">
          固件 {{ version }} · 已运行 {{ uptime }} · 存储 {{ storageText }}
        </div>
        <div class="hero-stats">
          <div class="hero-stat">
            <b>{{ (device.data && device.data.users) || 0 }}</b>
            <span>在库用户</span>
          </div>
          <div class="hero-stat">
            <b>{{ (device.data && device.data.log_total) || 0 }}</b>
            <span>门禁记录</span>
          </div>
          <div class="hero-stat">
            <b>{{ events.total || 0 }}</b>
            <span>本次事件</span>
          </div>
        </div>
      </div>

      <aside class="hero-side">
        <RouterLink class="video-tile" :to="{ name: 'video' }">
          <span class="video-tile__icon"><AppIcon name="video" :size="22" /></span>
          <span class="video-tile__txt">
            <b>监控画面</b>
            <small>点按打开实时画面</small>
          </span>
          <AppIcon name="chev" :size="17" />
        </RouterLink>

        <div class="status-list">
          <div class="status-row">
            <span class="status-k">局域网地址</span>
            <span class="status-v mono">{{ address }}</span>
          </div>
          <div class="status-row">
            <span class="status-k">时间同步</span>
            <span class="status-v">{{ ntpText }}</span>
          </div>
          <div class="status-row">
            <span class="status-k">本地时间</span>
            <span class="status-v mono clock">{{ clock }}</span>
          </div>
        </div>

        <AppButton
          variant="ghost"
          block
          :icon="online ? 'clock' : 'warn'"
          :disabled="!online"
          :loading="ntpBusy"
          @click="onNtp"
        >
          立即校正时间
        </AppButton>
      </aside>
    </div>

    <StatGrid :items="kpis" />

    <div class="cols">
      <AppCard title="网络配置">
        <NetworkCard
          :info="device.network"
          :pending="netBusy"
          @apply="onApplyNetwork"
          @refresh="refreshNetwork"
        />
      </AppCard>

      <AppCard title="实时门禁事件" :badge="events.status === 'open' ? 'LIVE' : ''">
        <EventFeed :items="events.items" />
        <div class="feed-foot">
          <span class="muted small">本次会话 {{ events.total || 0 }} 条</span>
          <AppButton variant="ghost" size="sm" icon="close" @click="clearFeed">清空</AppButton>
        </div>
      </AppCard>
    </div>
  </div>
</template>

<style scoped>
.dash {
  display: flex;
  flex-direction: column;
  gap: 16px;
}
.page-head {
  display: flex;
  align-items: flex-end;
  justify-content: space-between;
  gap: 16px;
  margin-bottom: 2px;
}
.page-title {
  font-size: 24px;
  line-height: 1.2;
  font-weight: 650;
  letter-spacing: -0.02em;
}
.page-sub {
  margin-top: 5px;
  font-size: 13px;
  color: var(--muted);
}
.page-actions {
  display: flex;
  gap: 8px;
  flex: none;
}
/* 状态带 */
.hero {
  display: grid;
  grid-template-columns: minmax(0, 1.35fr) minmax(280px, 0.65fr);
  gap: 16px;
}
.hero-main {
  position: relative;
  overflow: hidden;
  padding: 24px;
  border-radius: var(--radius-lg);
  color: #fff;
  background:
    radial-gradient(120% 140% at 88% 8%, rgba(96, 165, 250, 0.55), transparent 46%),
    linear-gradient(135deg, #0f2e6b 0%, var(--primary-dark) 62%, var(--primary) 100%);
}
.hero-main::after {
  content: '';
  position: absolute;
  right: -70px;
  bottom: -110px;
  width: 300px;
  height: 300px;
  border: 1px solid rgba(255, 255, 255, 0.16);
  border-radius: 50%;
}
.hero-kicker {
  font-size: 10.5px;
  letter-spacing: 0.12em;
  text-transform: uppercase;
  color: #bfd3ff;
}
.hero-title {
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 10px;
  margin: 8px 0 4px;
  font-size: 20px;
  font-weight: 650;
  letter-spacing: -0.01em;
}
.hero-pill {
  display: inline-flex;
  align-items: center;
  gap: 5px;
  padding: 3px 9px;
  border-radius: var(--radius-pill);
  font-size: 11px;
  font-weight: 600;
  background: rgba(255, 255, 255, 0.14);
  color: #eaf1ff;
}
.hero-pill i {
  width: 5px;
  height: 5px;
  border-radius: 50%;
  background: currentColor;
}
.hero-pill--on {
  color: #d1fadf;
}
.hero-pill--off {
  color: #fee4e2;
}
.hero-meta {
  font-size: 12.5px;
  color: #c6d6f7;
  overflow-wrap: anywhere;
}
.hero-stats {
  display: flex;
  flex-wrap: wrap;
  gap: 28px;
  margin-top: 26px;
  position: relative;
  z-index: 1;
}
.hero-stat b {
  display: block;
  font-size: 20px;
  font-weight: 650;
  font-variant-numeric: tabular-nums;
  letter-spacing: -0.01em;
}
.hero-stat span {
  font-size: 11.5px;
  color: #bfd3ff;
}
/* 右侧系统状态 */
.hero-side {
  display: flex;
  flex-direction: column;
  gap: 12px;
  min-width: 0;
  padding: 16px;
  background: #fff;
  border: 1px solid var(--line);
  border-radius: var(--radius-lg);
  box-shadow: var(--shadow);
}
.video-tile {
  display: flex;
  align-items: center;
  gap: 11px;
  padding: 13px;
  border-radius: 12px;
  color: #eaf1ff;
  text-decoration: none;
  background:
    radial-gradient(90% 120% at 50% 0%, #33475f 0%, var(--video-bg) 70%);
  transition: transform var(--dur-press) var(--ease-out);
}
.video-tile:active {
  transform: scale(0.99);
}
.video-tile:focus-visible {
  outline: none;
  box-shadow: var(--focus-ring);
}
.video-tile__icon {
  width: 36px;
  height: 36px;
  flex: none;
  display: grid;
  place-items: center;
  border-radius: 10px;
  background: rgba(255, 255, 255, 0.1);
}
.video-tile__txt {
  flex: 1;
  min-width: 0;
}
.video-tile__txt b {
  display: block;
  font-size: 13px;
  font-weight: 600;
}
.video-tile__txt small {
  display: block;
  margin-top: 1px;
  font-size: 11px;
  color: #a9b8d0;
}
.status-list {
  display: flex;
  flex-direction: column;
}
.status-row {
  display: flex;
  align-items: flex-start;
  justify-content: space-between;
  gap: 12px;
  padding: 8px 0;
  border-bottom: 1px dashed var(--line);
  font-size: 12.5px;
}
.status-row:last-child {
  border-bottom: 0;
}
.status-k {
  flex: none;
  color: var(--muted);
}
.status-v {
  text-align: right;
  overflow-wrap: anywhere;
}
.clock {
  font-size: 13px;
  font-weight: 600;
}
.cols {
  display: grid;
  grid-template-columns: minmax(0, 1.15fr) minmax(0, 0.85fr);
  gap: 16px;
  align-items: start;
}
.feed-foot {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  padding-top: 12px;
  margin-top: 12px;
  border-top: 1px solid var(--line);
}
@media (max-width: 980px) {
  .hero,
  .cols {
    grid-template-columns: 1fr;
  }
}
@media (max-width: 560px) {
  .page-head {
    align-items: flex-start;
    flex-direction: column;
  }
  .hero-main {
    padding: 20px;
  }
  .hero-stats {
    gap: 20px;
  }
}
</style>