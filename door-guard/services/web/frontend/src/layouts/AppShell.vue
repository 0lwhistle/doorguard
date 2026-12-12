<!--
  AppShell.vue — 登录后的外壳（侧栏导航 + 顶栏 + 内容区）

  只做布局与导航，不取业务数据：设备快照/实时连接状态都来自 stores，
  这样换布局不影响任何视图。
  手感：顶栏不做循环渐变动画；侧栏只做背景/文字过渡；<900px 侧栏变顶部
  横向滚动导航（保持 7 个入口都在，不擅自改信息架构）。
-->
<script setup>
import { computed, onMounted, onUnmounted } from 'vue'
import { RouterLink, RouterView, useRoute, useRouter } from 'vue-router'
import AppIcon from '../components/AppIcon.vue'
import AppButton from '../components/AppButton.vue'
import { device, refresh, startPolling, stopPolling } from '../stores/device'
import { events, start as startEvents, stop as stopEvents } from '../stores/events'
import { doLogout, session } from '../stores/session'
import { connText } from '../utils/format'

const router = useRouter()
const route = useRoute()

const NAV_GROUPS = [
  {
    label: '概览',
    items: [
      { to: '/', name: 'dashboard', label: '设备概览', icon: 'gauge' },
      { to: '/video', name: 'video', label: '监控画面', icon: 'video' },
    ],
  },
  {
    label: '管理',
    items: [
      { to: '/users', name: 'users', label: '用户管理', icon: 'users' },
      { to: '/logs', name: 'logs', label: '记录查询', icon: 'list' },
      { to: '/settings', name: 'settings', label: '系统设置', icon: 'sliders' },
    ],
  },
  {
    label: '系统',
    items: [
      { to: '/firmware', name: 'firmware', label: '固件升级', icon: 'upload' },
      { to: '/account', name: 'account', label: '账号安全', icon: 'key' },
    ],
  },
]

const version = computed(() => (device.data ? device.data.version : '—'))
const crumb = computed(() => (route.meta && route.meta.title) || '设备概览')

async function onLogout() {
  stopEvents()
  stopPolling()
  await doLogout()
  router.replace({ name: 'login' })
}

onMounted(() => {
  refresh().catch((e) => {
    /* 401 已由 client 处理回登录页；其它错误给出可读提示 */
    if (e.status !== 401) session.error = e.message
  })
  startEvents()
  startPolling()
})

onUnmounted(() => {
  stopEvents()
  stopPolling()
})
</script>

<template>
  <div class="shell">
    <aside class="side">
      <div class="side__brand">
        <span class="brand-mark" aria-hidden="true"><AppIcon name="door" :size="19" /></span>
        <span class="brand-text">
          <b>door-guard</b>
          <small>ACCESS CONSOLE</small>
        </span>
      </div>

      <nav class="side__nav" aria-label="主导航">
        <div v-for="group in NAV_GROUPS" :key="group.label" class="nav-group">
          <div class="nav-label">{{ group.label }}</div>
          <RouterLink
            v-for="item in group.items"
            :key="item.name"
            class="nav"
            active-class="nav--on"
            :to="item.to"
          >
            <AppIcon :name="item.icon" :size="17" />
            <span>{{ item.label }}</span>
          </RouterLink>
        </div>
      </nav>

      <div class="side__foot">
        <span class="mono">{{ version }}</span>
        <span>本地管理</span>
      </div>
    </aside>

    <div class="main">
      <header class="topbar">
        <div class="crumb">门禁上位机 <span aria-hidden="true">/</span> <b>{{ crumb }}</b></div>
        <div class="topbar__right">
          <span
            class="live"
            :class="events.status === 'open' ? 'live--on' : events.status === 'connecting' ? 'live--connecting' : 'live--off'"
            :title="connText(events.status)"
            :aria-label="connText(events.status)"
            role="status"
          >
            <i class="pulse" aria-hidden="true"></i>
            <span class="small">{{ connText(events.status) }}</span>
          </span>
          <span class="who">
            <span class="avatar" aria-hidden="true">管</span>
            <span class="who__name small">{{ session.user || '管理员' }}</span>
          </span>
          <AppButton variant="ghost" size="sm" icon="logout" @click="onLogout">退出</AppButton>
        </div>
      </header>

      <div v-if="session.pwdDefault" class="banner-wrap">
        <div class="banner">
          <span class="banner__ico" aria-hidden="true">!</span>
          <span>当前仍是出厂默认口令,局域网内任何人都能登录。请立即修改账号与口令。</span>
          <RouterLink class="banner__link" :to="{ name: 'account' }">去修改</RouterLink>
        </div>
      </div>

      <main class="content">
        <RouterView v-slot="{ Component }">
          <transition name="view" mode="out-in">
            <component :is="Component" />
          </transition>
        </RouterView>
      </main>
    </div>
  </div>
</template>

<style scoped>
.shell {
  display: flex;
  min-height: 100dvh;
}
/* ---- 侧栏 ---- */
.side {
  display: flex;
  flex-direction: column;
  width: var(--sidebar-w);
  flex: 0 0 var(--sidebar-w);
  padding: 20px 14px 16px;
  background: #fff;
  border-right: 1px solid var(--line);
}
.side__brand {
  display: flex;
  align-items: center;
  gap: 10px;
  padding: 2px 8px 20px;
}
.brand-mark {
  width: 34px;
  height: 34px;
  flex: none;
  border-radius: 10px;
  display: grid;
  place-items: center;
  color: #fff;
  background: var(--primary);
  box-shadow: 0 2px 6px rgba(37, 99, 235, 0.28);
}
.brand-text {
  display: flex;
  flex-direction: column;
  line-height: 1.2;
}
.brand-text b {
  font-size: 14.5px;
  font-weight: 650;
  letter-spacing: -0.01em;
}
.brand-text small {
  margin-top: 2px;
  font-size: 9.5px;
  letter-spacing: 0.1em;
  color: var(--muted);
}
.side__nav {
  display: flex;
  flex-direction: column;
  gap: 18px;
}
.nav-group {
  display: flex;
  flex-direction: column;
  gap: 2px;
}
.nav-label {
  padding: 0 10px;
  margin-bottom: 5px;
  font-size: 10.5px;
  font-weight: 600;
  letter-spacing: 0.09em;
  text-transform: uppercase;
  color: var(--muted);
}
.nav {
  display: flex;
  align-items: center;
  gap: 10px;
  height: 38px;
  padding: 0 10px;
  border-radius: 8px;
  color: var(--muted);
  text-decoration: none;
  font-size: 13.5px;
  font-weight: 500;
  transition:
    background 150ms var(--ease-out),
    color 150ms var(--ease-out);
}
.nav :deep(svg) {
  color: var(--muted);
  flex: none;
  transition: color 150ms var(--ease-out);
}
@media (hover: hover) and (pointer: fine) {
  .nav:hover {
    background: var(--surface-2);
    color: var(--text);
  }
}
.nav--on,
.nav--on:hover {
  background: var(--primary-light);
  color: var(--primary-deep);
  font-weight: 600;
}
.nav--on :deep(svg) {
  color: var(--primary);
}
.side__foot {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 8px;
  margin-top: auto;
  padding: 14px 8px 0;
  border-top: 1px solid var(--line);
  font-size: 11px;
  color: var(--muted);
}
/* ---- 主区 ---- */
.main {
  flex: 1;
  min-width: 0;
  display: flex;
  flex-direction: column;
}
.topbar {
  position: sticky;
  top: 0;
  z-index: 20;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  height: var(--header-h);
  padding: 0 28px;
  background: rgba(255, 255, 255, 0.94);
  border-bottom: 1px solid var(--line);
  backdrop-filter: blur(8px);
}
.crumb {
  min-width: 0;
  font-size: 13px;
  color: var(--muted);
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.crumb span {
  margin: 0 4px;
  color: var(--line-strong);
}
.crumb b {
  color: var(--text);
  font-weight: 600;
}
.topbar__right {
  display: flex;
  align-items: center;
  gap: 12px;
  flex: none;
}
.live {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  padding: 4px 10px;
  border: 1px solid var(--line);
  border-radius: var(--radius-pill);
  background: var(--surface-2);
  font-size: 12px;
  color: var(--muted);
}
.pulse {
  width: 7px;
  height: 7px;
  border-radius: 50%;
  background: var(--line-strong);
}
.live--on .pulse {
  background: var(--ok);
  box-shadow: 0 0 0 3px rgba(18, 183, 106, 0.14);
  animation: soft-pulse 2.4s ease-in-out infinite;
}
.live--on {
  color: var(--ok-text);
  border-color: var(--ok-bg);
  background: var(--ok-bg);
}
.live--off .pulse {
  background: var(--err);
}
.live--connecting .pulse {
  background: var(--warn);
}
.live--connecting {
  color: var(--warn-text);
  border-color: var(--warn-line);
  background: var(--warn-bg);
}
.who {
  display: flex;
  align-items: center;
  gap: 8px;
}
.avatar {
  width: 28px;
  height: 28px;
  border-radius: 50%;
  display: grid;
  place-items: center;
  background: var(--primary-light);
  color: var(--primary-deep);
  font-size: 11px;
  font-weight: 650;
}
.who__name {
  color: var(--muted);
}
/* ---- 默认口令横幅 ---- */
.banner-wrap {
  width: 100%;
  max-width: var(--content-max);
  margin: 16px auto 0;
  padding: 0 28px;
}
.banner {
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 11px;
  padding: 11px 14px;
  border: 1px solid var(--warn-line);
  border-radius: 12px;
  background: var(--warn-bg);
  color: var(--warn-text);
  font-size: 12.5px;
  animation: fade-in 200ms var(--ease-out) both;
}
.banner > span:not(.banner__ico) {
  flex: 1;
  min-width: 0;
  overflow-wrap: anywhere;
}
.banner__ico {
  display: grid;
  place-items: center;
  flex: none;
  width: 20px;
  height: 20px;
  border-radius: 50%;
  background: var(--warn);
  color: #fff;
  font-weight: 700;
  font-size: 12px;
}
.banner__link {
  margin-left: auto;
  flex: none;
  font-weight: 600;
  color: var(--warn-text);
}
.content {
  width: 100%;
  max-width: var(--content-max);
  margin: 0 auto;
  padding: 26px 28px 40px;
}
/* 窄屏：侧栏变顶部横向滚动导航（7 个入口一个不少） */
@media (max-width: 900px) {
  .shell {
    flex-direction: column;
  }
  .side {
    width: 100%;
    flex: none;
    flex-direction: row;
    flex-wrap: wrap;
    align-items: center;
    gap: 6px;
    padding: 10px 14px;
    border-right: 0;
    border-bottom: 1px solid var(--line);
  }
  .side__brand,
  .side__foot,
  .nav-label {
    display: none;
  }
  .side__nav {
    flex: 1 1 100%;
    flex-direction: row;
    flex-wrap: wrap;
    gap: 4px;
  }
  .nav-group {
    display: contents;
  }
  .nav {
    height: 44px;
    padding: 0 6px;
    gap: 6px;
    font-size: 12px;
    white-space: nowrap;
  }
  .nav :deep(svg) {
    width: 14px;
    height: 14px;
  }
  .topbar {
    padding: 0 16px;
  }
  .crumb {
    display: none;
  }
  .banner-wrap {
    padding: 0 16px;
  }
  .content {
    padding: 18px 16px 32px;
  }
}
@media (max-width: 560px) {
  .who__name {
    display: none;
  }
  .topbar {
    height: 56px;
  }
  .banner {
    align-items: flex-start;
  }
}
</style>