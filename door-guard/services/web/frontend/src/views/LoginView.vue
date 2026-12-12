<!--
  LoginView.vue — 登录页

  行为与旧版一致（回车提交、错误抖动、默认凭据提示），换成左右分栏：
  左侧品牌叙事（桌面）/ 隐藏（窄屏），右侧表单。
  手感：错误只抖动卡片，不改变布局；错误文案预留高度，按钮不跳。
-->
<script setup>
import { ref } from 'vue'
import { useRouter } from 'vue-router'
import AppButton from '../components/AppButton.vue'
import AppField from '../components/AppField.vue'
import AppIcon from '../components/AppIcon.vue'
import { doLogin, isLoggedIn, session } from '../stores/session'

const router = useRouter()
const user = ref('admin')
const pwd = ref('')
const shake = ref(false)

async function onSubmit() {
  const ok = await doLogin(user.value.trim(), pwd.value)
  if (ok) {
    pwd.value = ''
    await router.replace({ name: 'dashboard' })
    return
  }
  shake.value = false
  /* 强制重排，让同一个抖动动画能连续触发 */
  requestAnimationFrame(() => {
    shake.value = true
  })
}

if (isLoggedIn.value) router.replace({ name: 'dashboard' })
</script>

<template>
  <div class="login">
    <section class="login-brand" aria-hidden="true">
      <div class="login-brand__mark">
        <span class="brand-mark"><AppIcon name="door" :size="19" /></span>
        <span>door-guard</span>
      </div>

      <div class="login-visual">
        <div class="door"></div>
        <div class="scan"></div>
      </div>

      <div class="login-copy">
        <h1>门禁，从一张<br />清晰的脸开始。</h1>
        <p>人脸、指纹、密码三因子本地判决；断网可用，每次通行全链路留痕。</p>
        <div class="login-points">
          <div class="login-point"><AppIcon name="check" :size="16" />人脸识别 / 活体检测</div>
          <div class="login-point"><AppIcon name="check" :size="16" />指纹与密码兜底</div>
          <div class="login-point"><AppIcon name="check" :size="16" />记录、告警、远程管理</div>
        </div>
      </div>
    </section>

    <section class="login-form">
      <form class="login-card" :class="{ 'anim-shake': shake }" @submit.prevent="onSubmit">
        <div class="login-card__mobile-brand">
          <span class="brand-mark"><AppIcon name="door" :size="19" /></span>
          <span>door-guard</span>
        </div>
        <h2>管理员登录</h2>
        <p class="login-card__sub">使用设备管理员账号进入上位机。</p>

        <AppField v-model="user" label="账号" autocomplete="username" />
        <AppField
          v-model="pwd"
          label="口令"
          type="password"
          autocomplete="current-password"
          @enter="onSubmit"
        />

        <p class="login-card__err" role="alert">{{ session.error }}</p>
        <AppButton block :loading="session.busy" type="submit">登录</AppButton>

        <div class="login-note">
          当前仍是出厂默认口令，局域网内任何人都能登录。登录后请立即修改账号与口令。
        </div>
        <p class="login-foot">door-guard · 本地管理，不上传人脸数据</p>
      </form>
    </section>
  </div>
</template>

<style scoped>
.login {
  min-height: 100dvh;
  display: grid;
  grid-template-columns: 1.05fr 0.95fr;
  background: var(--card);
}
/* 左侧品牌区 */
.login-brand {
  position: relative;
  overflow: hidden;
  display: flex;
  flex-direction: column;
  padding: 44px;
  color: #fff;
  background:
    radial-gradient(90% 70% at 20% 0%, rgba(96, 165, 250, 0.5), transparent 55%),
    linear-gradient(150deg, var(--ink-900) 0%, #123273 52%, var(--primary) 100%);
}
.login-brand__mark {
  display: flex;
  align-items: center;
  gap: 10px;
  font-size: 14.5px;
  font-weight: 650;
}
.login-brand__mark .brand-mark {
  width: 34px;
  height: 34px;
  border-radius: 10px;
  display: grid;
  place-items: center;
  background: rgba(255, 255, 255, 0.14);
}
.login-visual {
  position: absolute;
  right: 34px;
  top: 96px;
  width: 190px;
  height: 300px;
  opacity: 0.9;
}
.login-visual .door {
  position: absolute;
  inset: 0;
  border: 1px solid rgba(255, 255, 255, 0.28);
  border-radius: 18px;
  background: linear-gradient(180deg, rgba(255, 255, 255, 0.12), rgba(255, 255, 255, 0.02));
}
.login-visual .door::before {
  content: '';
  position: absolute;
  right: 18px;
  top: 50%;
  width: 8px;
  height: 8px;
  border-radius: 50%;
  background: #93c5fd;
  box-shadow: 0 0 16px rgba(147, 197, 253, 0.8);
}
.login-visual .scan {
  position: absolute;
  left: -30px;
  top: 84px;
  width: 250px;
  height: 150px;
  border: 2px solid rgba(52, 211, 153, 0.85);
  border-radius: 18px;
}
.login-visual .scan::before,
.login-visual .scan::after {
  content: '';
  position: absolute;
  left: 50%;
  width: 120px;
  height: 2px;
  transform: translateX(-50%);
  background: linear-gradient(90deg, transparent, rgba(52, 211, 153, 0.9), transparent);
}
.login-copy {
  position: relative;
  z-index: 1;
  margin-top: auto;
  max-width: 430px;
}
.login-copy h1 {
  margin: 0 0 12px;
  font-size: 32px;
  line-height: 1.22;
  letter-spacing: -0.025em;
  font-weight: 650;
}
.login-copy p {
  margin: 0;
  max-width: 38ch;
  color: #bfd3ff;
  font-size: 13.5px;
}
.login-points {
  display: flex;
  flex-direction: column;
  gap: 11px;
  margin-top: 30px;
}
.login-point {
  display: flex;
  align-items: center;
  gap: 9px;
  font-size: 13px;
  color: #dbe5f8;
}
.login-point :deep(svg) {
  color: #86efac;
  flex: none;
}
/* 右侧表单 */
.login-form {
  display: grid;
  place-items: center;
  padding: 44px;
  background:
    radial-gradient(1200px 600px at 50% -10%, var(--primary-light) 0%, var(--bg) 60%);
}
.login-card {
  display: flex;
  flex-direction: column;
  gap: 14px;
  width: 100%;
  max-width: 350px;
}
.login-card__mobile-brand {
  display: none;
  align-items: center;
  gap: 9px;
  margin-bottom: 6px;
  font-size: 14.5px;
  font-weight: 650;
  color: var(--text);
}
.login-card__mobile-brand .brand-mark {
  width: 32px;
  height: 32px;
  border-radius: 9px;
  display: grid;
  place-items: center;
  color: #fff;
  background: var(--primary);
}
.login-card h2 {
  margin: 0;
  font-size: 23px;
  letter-spacing: -0.02em;
  font-weight: 650;
}
.login-card__sub {
  margin: -8px 0 4px;
  font-size: 13px;
  color: var(--muted);
}
.login-card__err {
  min-height: 18px;
  margin: -4px 0 0;
  font-size: 12.5px;
  color: var(--err-text);
}
.login-note {
  padding: 10px 12px;
  border: 1px solid var(--warn-line);
  border-radius: 10px;
  background: var(--warn-bg);
  color: var(--warn-text);
  font-size: 12px;
  line-height: 1.55;
}
.login-foot {
  margin: 2px 0 0;
  text-align: center;
  font-size: 11.5px;
  color: var(--muted);
}
@media (max-width: 900px) {
  .login {
    grid-template-columns: 1fr;
  }
  .login-brand {
    display: none;
  }
  .login-form {
    padding: 28px 20px;
    align-items: start;
    padding-top: 56px;
  }
  .login-card__mobile-brand {
    display: flex;
  }
}
</style>