<!--
  AccountView.vue — 账号安全（改账号/口令）

  提交前只做"两次口令一致"这种纯前端能判断的检查；账号/口令的合法性由服务端
  权威校验（与设备端同一份规则），错误文案直接呈现服务端返回的 msg。
  成功后本地一律登出（服务端已吊销全部会话），强制用新凭据登录。
-->
<script setup>
import { reactive, ref, watch } from 'vue'
import { useRouter } from 'vue-router'
import AppButton from '../components/AppButton.vue'
import AppCard from '../components/AppCard.vue'
import AppField from '../components/AppField.vue'
import { changeAccount } from '../api/auth'
import { afterCredentialChange, session } from '../stores/session'
import { toast } from '../stores/toast'

const router = useRouter()
const form = reactive({ user: session.user || '', oldPwd: '', pwd: '', confirm: '' })
const busy = ref(false)

/* 直接刷新在 /account 时,设备快照可能晚于本页挂载;账号到位后补进空表单 */
watch(
  () => session.user,
  (u) => {
    if (u && !form.user) form.user = u
  },
)

async function onSave() {
  if (form.pwd !== form.confirm) {
    toast.err('两次输入的新口令不一致')
    return
  }
  if (!form.oldPwd) {
    toast.err('请先输入原口令')
    return
  }
  busy.value = true
  try {
    const res = await changeAccount({ user: form.user.trim(), oldPwd: form.oldPwd, pwd: form.pwd })
    toast.ok(res.msg || '已保存')
    form.oldPwd = form.pwd = form.confirm = ''
    afterCredentialChange()
    router.replace({ name: 'login' })
  } catch (err) {
    toast.err(err.message)
  } finally {
    busy.value = false
  }
}
</script>

<template>
  <div class="account">
    <div class="page-head">
      <div>
        <h1 class="page-title">账号安全</h1>
        <p class="page-sub">修改管理员账号与口令；成功后所有会话失效，需要用新凭据重新登录。</p>
      </div>
    </div>

    <AppCard title="管理员凭据">
      <div class="form">
        <AppField v-model="form.user" label="账号" size="sm" hint="3~31 位，字母/数字/-/_" />
        <AppField v-model="form.oldPwd" label="原口令" type="password" size="sm" autocomplete="current-password" />
        <AppField v-model="form.pwd" label="新口令" type="password" size="sm" autocomplete="new-password" hint="4~31 位，不能含空格" />
        <AppField v-model="form.confirm" label="确认新口令" type="password" size="sm" autocomplete="new-password" />
      </div>
      <div class="ops">
        <AppButton icon="check" :loading="busy" @click="onSave">保存并重新登录</AppButton>
      </div>
      <div class="note">
        账号与口令的合法性由设备端校验（与门禁用户同一份规则）；修改成功后所有会话失效。
      </div>
    </AppCard>
  </div>
</template>

<style scoped>
.account {
  display: flex;
  flex-direction: column;
  gap: 16px;
}
.page-head {
  display: flex;
  align-items: flex-end;
  justify-content: space-between;
  gap: 16px;
}
.page-title {
  font-size: 24px;
  line-height: 1.2;
  font-weight: 650;
  letter-spacing: -0.02em;
}
.page-sub {
  margin-top: 5px;
  max-width: 70ch;
  font-size: 13px;
  color: var(--muted);
}
.form {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 12px 16px;
  max-width: 760px;
  margin-bottom: 16px;
}
.ops {
  display: flex;
  gap: 8px;
  padding-top: 16px;
  border-top: 1px solid var(--line);
}
.note {
  margin-top: 14px;
  padding: 10px 12px;
  border-radius: 10px;
  background: var(--surface-2);
  color: var(--muted);
  font-size: 12px;
  line-height: 1.55;
}
@media (max-width: 700px) {
  .form {
    grid-template-columns: 1fr;
  }
}
</style>