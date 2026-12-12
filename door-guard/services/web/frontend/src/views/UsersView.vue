<!--
  UsersView.vue — 用户管理(列表 / 添加 / 编辑 / 删除 / 改密 / 人脸录入;IC 卡
  录入 UI 由 IC_UI_ENABLED 门控,业务挂起期间隐藏,API 不受影响)

  与设备端同一套业务规则:字段校验 JS 版先反馈,服务端(storage 层权威)
  兜底,错误文案直接呈现服务端 msg。删除/清人脸/人脸录入是受理制(经
  enroll 服务与视觉后端,DB+特征库+头像一起动),结果经 WS enroll 消息
  (seq 配对)回推后刷新确认;IC 卡绑定是同步落库(卡号直输,无提取链路)。
  验证方式勾选受「方式位 ⇒ 已录凭据」约束:未录入的方式在服务端会被拒,
  前端直接禁用并标注。
  列表只做现有接口支持的字段,不展示后端没有的"启用/停用"状态。
-->
<script setup>
import { onMounted, onUnmounted, reactive, ref } from 'vue'
import AppButton from '../components/AppButton.vue'
import AppCard from '../components/AppCard.vue'
import AppField from '../components/AppField.vue'
import AppPager from '../components/AppPager.vue'
import DataTable from '../components/DataTable.vue'
import StatusPill from '../components/StatusPill.vue'
import { DEFAULT_PAGE_SIZE } from '../api/logs'
import { onEnrollResult } from '../stores/events'
import {
  AUTH_FLAGS, CARD_NO_HINT, NAME_HINT, PWD_HINT, ROLE_TEXT, ROLES, UID_HINT,
  addUser, clearUserFace, clearUserIc, deleteUser, downscaleJpeg, listUsers,
  normalizeCardNo, setUserFace, setUserIc, setUserPwd, updateUser,
  validCardNo, validName, validPwd, validUid,
} from '../api/users'
import { toast } from '../stores/toast'

/* IC 卡业务挂起(2026-10):只屏蔽上位机 UI,users.js API 与服务端原样保留;
 * 恢复业务时改回 true,列表列/验证方式勾选/绑定块随开关一起回来 */
const IC_UI_ENABLED = false

const COLUMNS = [
  { key: 'user', label: '用户' },
  { key: 'roleText', label: '权限', width: '11%' },
  { key: 'authText', label: '验证方式' },
  { key: 'faceText', label: '人脸', width: '11%' },
  ...(IC_UI_ENABLED ? [{ key: 'icText', label: 'IC 卡', width: '12%' }] : []),
  { key: 'ops', label: '操作', width: '30%' },
]

/* UI 可见的验证方式位:IC 挂起时不渲染(勾选与验证方式列都不出现);
 * openEdit 初值仍按全集 AUTH_FLAGS 算,老用户已勾的 IC 位保存时原样保留 */
const UI_AUTH_FLAGS = IC_UI_ENABLED
  ? AUTH_FLAGS
  : AUTH_FLAGS.filter((a) => a.bit !== 8)

const rows = ref([])
const loading = ref(false)
const page = ref(1)
const pages = ref(1)
const total = ref(0)
const pageSize = ref(DEFAULT_PAGE_SIZE)

/* form: null=收起;add / edit(uid) 两用。creds = 该用户已录凭据
 * (has_face/has_finger/has_ic),验证方式勾选据此禁用 */
const form = ref(null)
const busy = ref(false)
const f = reactive({ uid: '', name: '', pwd: '', role: 0, flags: [4] })

/* 人脸上传状态(编辑表单内;受理制,seq 配对 WS 回执) */
const fileInput = ref(null)
const previewUrl = ref('')
const uploading = ref(false)
let pendingSeq = null

/* 各方式位是否可勾:编辑 = 对应凭据已录;添加 = 仅密码(密码必填恒有) */
function bitEnabled(bit) {
  if (!form.value) return false
  if (form.value.mode === 'add') return bit === 4
  const c = form.value.creds
  if (bit === 1) return !!c.has_face
  if (bit === 2) return !!c.has_finger
  if (bit === 8) return !!c.has_ic
  return true
}

function authText(row) {
  return UI_AUTH_FLAGS.filter((a) => row.auth_flags & a.bit).map((a) => a.label).join('/') || '—'
}

function decorate(row) {
  return {
    ...row,
    roleText: ROLE_TEXT[row.role] || '?',
    authText: authText(row),
    faceText: row.has_face ? '已录入' : '无',
    icText: row.ic_mask || '无',
  }
}

function avatarText(name) {
  return (name || '?').trim().slice(0, 1) || '?'
}

function roleKind(role) {
  if (role === 1) return 'info'
  if (role === 2) return 'danger'
  return 'neutral'
}

async function load(next = page.value) {
  loading.value = true
  try {
    const res = await listUsers({ page: next, pageSize: pageSize.value })
    rows.value = res.users.map(decorate)
    page.value = res.page
    pages.value = res.pages
    total.value = res.total
  } catch (err) {
    toast.err(err.message)
  } finally {
    loading.value = false
  }
}

function openAdd() {
  form.value = { mode: 'add' }
  f.uid = ''
  f.name = ''
  f.pwd = ''
  f.role = 0
  f.flags = [4]
  previewUrl.value = ''
}

function openEdit(row) {
  form.value = {
    mode: 'edit',
    uid: row.uid,
    creds: {
      has_face: row.has_face, has_finger: row.has_finger, has_ic: row.has_ic,
      ic_mask: row.ic_mask || '',
    },
  }
  f.uid = row.uid
  f.name = row.name
  f.pwd = ''
  f.role = row.role
  /* 初始勾选 = 库值;未录入的方式直接不勾(服务端会拒,前端禁用) */
  f.flags = AUTH_FLAGS.filter((a) => (row.auth_flags & a.bit) && bitEnabled(a.bit)).map((a) => a.bit)
  previewUrl.value = ''
}

function closeForm() {
  form.value = null
  previewUrl.value = ''
  pendingSeq = null
  if (fileInput.value) fileInput.value.value = ''
}

function flagsValue() {
  return f.flags.reduce((acc, bit) => acc | bit, 0)
}

/** 逐字段校验(与设备端 valid.c 同规则),返回第一个错误文案或 '' */
function validate({ needPwd }) {
  if (form.value.mode === 'add' && !validUid(f.uid.trim())) return UID_HINT
  if (!validName(f.name)) return NAME_HINT
  if (needPwd && !validPwd(f.pwd)) return PWD_HINT
  if (flagsValue() === 0) return '至少勾选一种验证方式'
  return ''
}

async function onSave() {
  const needPwd = form.value.mode === 'add'
  const errText = validate({ needPwd })
  if (errText) {
    toast.err(errText)
    return
  }
  busy.value = true
  try {
    if (form.value.mode === 'add') {
      const res = await addUser({
        uid: f.uid.trim(), name: f.name, pwd: f.pwd,
        role: f.role, authFlags: flagsValue(),
      })
      toast.ok(res.msg || '已添加')
    } else {
      const res = await updateUser({
        uid: form.value.uid, name: f.name,
        role: f.role, authFlags: flagsValue(),
      })
      toast.ok(res.msg || '已保存')
    }
    closeForm()
    await load(1)
  } catch (err) {
    toast.err(err.message)
  } finally {
    busy.value = false
  }
}

/* ---- 人脸照片录入/重录(受理制) ---- */

async function onPickFile(ev) {
  const file = ev.target.files && ev.target.files[0]
  if (!file) return
  if (!/^image\//.test(file.type)) {
    toast.err('请选择图片文件')
    return
  }
  try {
    /* 先降采样再上传:最长边 1024,q85(实测 50~200KB,远低于服务端
     * 512KB 硬顶);canvas 重编码同时抹掉 EXIF/方向 */
    const { blob, width, height } = await downscaleJpeg(file)
    if (blob.size > 512 * 1024) {
      toast.err('图片过大,请换一张尺寸更小的照片')
      return
    }
    previewUrl.value = URL.createObjectURL(blob)
    uploading.value = true
    const res = await setUserFace({ uid: form.value.uid, blob })
    pendingSeq = res.seq ?? null
    toast.info(res.msg || '已受理,正在提取人脸特征')
  } catch (err) {
    toast.err(err.message || '上传失败')
  } finally {
    uploading.value = false
    if (fileInput.value) fileInput.value.value = ''
  }
}

/* WS enroll 回执:kind=0(人脸)且 seq 配对(或非本人上传的提示落地)→ 刷新 */
const unsubEnroll = onEnrollResult((msg) => {
  if (msg.kind !== 0) return
  if (pendingSeq !== null && msg.seq === pendingSeq) {
    pendingSeq = null
    load(page.value)
  }
})

/* ---- IC 卡绑定/解绑(同步落库;卡号直输,与设备端刷卡同一服务端实现) ---- */

async function onBindIc() {
  const raw = window.prompt(
    `为用户 ${form.value.uid} 绑定 IC 卡\n输入卡号(8~30 位十六进制,设备端录入页可读出):`,
  )
  if (raw === null) return
  const no = normalizeCardNo(raw)
  if (!no) return
  if (!validCardNo(no)) {
    toast.err(CARD_NO_HINT)
    return
  }
  try {
    const res = await setUserIc({ uid: form.value.uid, cardNo: no })
    toast.ok(res.msg || 'IC 卡已绑定')
    form.value.creds.has_ic = true
    form.value.creds.ic_mask = res.ic_mask || '********'
    load(page.value)
  } catch (err) {
    toast.err(err.message)
  }
}

async function onUnbindIc() {
  if (!window.confirm(`确认解绑 ${form.value.uid} 的 IC 卡?解绑后刷卡验证立即失效。`)) return
  try {
    await clearUserIc({ uid: form.value.uid })
    toast.ok('IC 卡已解绑')
    form.value.creds.has_ic = false
    form.value.creds.ic_mask = ''
    load(page.value)
  } catch (err) {
    toast.err(err.message)
  }
}

async function onResetPwd(row) {
  const pwd = window.prompt(`为用户 ${row.uid}(${row.name})设置新密码,4~31 位可见字符、不含空格:`)
  if (pwd === null) return
  if (!validPwd(pwd)) {
    toast.err(PWD_HINT)
    return
  }
  try {
    const res = await setUserPwd({ uid: row.uid, pwd })
    toast.ok(res.msg || '密码已更新')
  } catch (err) {
    toast.err(err.message)
  }
}

async function onClearFace(row) {
  if (!row.has_face) {
    toast.info('该用户没有已录人脸')
    return
  }
  if (!window.confirm(`确认清除 ${row.uid}(${row.name})的已录人脸?`)) return
  try {
    const res = await clearUserFace({ uid: row.uid })
    toast.ok(res.msg || '清除请求已受理')
    setTimeout(() => load(), 600)      // 受理制:稍候刷新看结果
  } catch (err) {
    toast.err(err.message)
  }
}

async function onDelete(row) {
  if (!window.confirm(`确认删除用户 ${row.uid}(${row.name})?该操作不可恢复。`)) return
  try {
    const res = await deleteUser({ uid: row.uid })
    toast.ok(res.msg || '删除请求已受理')
    if (form.value && form.value.mode === 'edit' && form.value.uid === row.uid)
      closeForm()
    setTimeout(() => load(), 600)
  } catch (err) {
    toast.err(err.message)
  }
}

onMounted(() => {
  load()
})

onUnmounted(() => {
  unsubEnroll()
})
</script>

<template>
  <div class="users">
    <div class="page-head">
      <div>
        <h1 class="page-title">{{ form ? (form.mode === 'add' ? '添加用户' : '编辑用户') : '用户管理' }}</h1>
        <p class="page-sub">
          {{ form ? `用户 ID ${form.uid || '待分配'}` : `共 ${total} 人 · 人脸可在编辑页上传，指纹在设备端录入` }}
        </p>
      </div>
      <div class="page-actions">
        <AppButton v-if="!form" size="sm" icon="plus" @click="openAdd">添加用户</AppButton>
        <AppButton v-else variant="ghost" size="sm" icon="left" @click="closeForm">返回列表</AppButton>
      </div>
    </div>

    <!-- 列表 -->
    <AppCard v-if="!form">
      <div class="toolbar">
        <span class="muted small">按用户 ID 顺序 · 每页 {{ pageSize }} 条</span>
        <span class="toolbar__right">
          <span class="mobile-hint muted small">表格可左右滑动</span>
          <AppButton variant="ghost" size="sm" icon="refresh" :loading="loading" @click="load(page)">刷新</AppButton>
        </span>
      </div>
      <DataTable bare :columns="COLUMNS" :rows="rows" row-key="uid" :loading="loading">
        <template #cell-user="{ row }">
          <div class="cell-user">
            <span class="avatar" :class="{ 'avatar--black': row.role === 2 }" aria-hidden="true">
              {{ avatarText(row.name) }}
            </span>
            <div class="cell-user__txt">
              <div class="cell-user__name" :title="row.name">{{ row.name }}</div>
              <div class="cell-user__id mono">ID {{ row.uid }}</div>
            </div>
          </div>
        </template>
        <template #cell-roleText="{ row }">
          <StatusPill :kind="roleKind(row.role)" :label="row.roleText" />
        </template>
        <template #cell-faceText="{ row }">
          <StatusPill v-if="row.has_face" kind="pass" label="已录入" />
          <span v-else class="muted small">未录入</span>
        </template>
        <template #cell-icText="{ row }">
          <span :class="{ dim: !row.ic_mask }">{{ row.icText }}</span>
        </template>
        <template #cell-ops="{ row }">
          <span class="cell-ops">
            <AppButton size="sm" variant="ghost" @click="openEdit(row)">编辑</AppButton>
            <AppButton size="sm" variant="ghost" @click="onResetPwd(row)">改密</AppButton>
            <AppButton size="sm" variant="ghost" @click="onClearFace(row)">清人脸</AppButton>
            <AppButton size="sm" variant="danger-ghost" @click="onDelete(row)">删除</AppButton>
          </span>
        </template>
      </DataTable>
      <AppPager :page="page" :pages="pages" :total="total" @change="load" />
    </AppCard>

    <!-- 添加/编辑 -->
    <AppCard v-else>
      <div class="form-grid">
        <AppField
          v-if="form.mode === 'add'"
          v-model="f.uid"
          label="用户 ID"
          size="sm"
          :hint="UID_HINT"
        />
        <AppField v-else label="用户 ID" :model-value="form.uid" size="sm" disabled />
        <AppField v-model="f.name" label="姓名" size="sm" :hint="NAME_HINT" />
        <AppField v-model="f.pwd" label="初始密码" type="password" size="sm" :hint="PWD_HINT" />
        <AppField v-model="f.role" label="权限" size="sm" :options="ROLES" />
      </div>

      <div class="flags">
        <span class="flags__label">验证方式</span>
        <div class="flags__list">
          <label
            v-for="a in UI_AUTH_FLAGS"
            :key="a.bit"
            class="flags__item"
            :class="{ disabled: !bitEnabled(a.bit) }"
          >
            <input
              v-model="f.flags"
              type="checkbox"
              :value="a.bit"
              :disabled="!bitEnabled(a.bit)"
            />
            <span>{{ a.label }}<template v-if="!bitEnabled(a.bit)">（未录入）</template></span>
          </label>
        </div>
        <span class="muted small">未录入的方式不能勾选；人脸可在本页上传，指纹在设备端录入。</span>
      </div>

      <div v-if="form.mode === 'edit'" class="face-upload">
        <div class="face-upload__head">
          <span class="face-upload__title">人脸照片</span>
          <span class="muted small">{{ form.creds.has_face ? '重录将覆盖已录人脸' : '尚未录入' }}</span>
        </div>
        <div class="face-upload__row">
          <img v-if="previewUrl" :src="previewUrl" class="face-upload__preview" alt="预览" />
          <input
            ref="fileInput"
            type="file"
            accept="image/*"
            class="hidden-input"
            @change="onPickFile"
          />
          <AppButton
            size="sm"
            variant="ghost"
            :loading="uploading"
            @click="fileInput && fileInput.click()"
          >
            {{ form.creds.has_face ? '重录人脸' : '上传人脸' }}
          </AppButton>
          <span class="muted small">选图后自动降采样（最长边 1024）上传；提取在设备端后台进行，完成后提示结果。</span>
        </div>
      </div>

      <div v-if="form.mode === 'edit' && IC_UI_ENABLED" class="ic-bind">
        <span class="small muted">
          IC 卡（{{ form.creds.ic_mask ? `已绑定 ${form.creds.ic_mask}` : '尚未绑定' }}）
        </span>
        <div class="face-upload__row">
          <AppButton size="sm" variant="ghost" @click="onBindIc">
            {{ form.creds.ic_mask ? '重绑 IC 卡' : '录入 IC 卡' }}
          </AppButton>
          <AppButton v-if="form.creds.ic_mask" size="sm" variant="ghost" @click="onUnbindIc">
            解绑
          </AppButton>
        </div>
        <span class="small muted">卡号直输（设备端录入页读出或卡面印刷）；也可在设备端编辑页刷卡录入</span>
      </div>

      <div class="ops">
        <AppButton icon="check" :loading="busy" @click="onSave">保存</AppButton>
        <AppButton variant="ghost" @click="closeForm">取消</AppButton>
      </div>
      <p class="muted small ops-note">
        新用户必须设密码；未录入的方式不能勾选（人脸可本页上传，指纹在设备端录入）。
      </p>
    </AppCard>
  </div>
</template>

<style scoped>
.users {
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
  font-size: 13px;
  color: var(--muted);
}
.page-actions {
  display: flex;
  gap: 8px;
  flex: none;
}
.toolbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  padding-bottom: 12px;
  margin-bottom: 2px;
  border-bottom: 1px solid var(--line);
}
.toolbar__right {
  display: flex;
  align-items: center;
  gap: 8px;
}
.mobile-hint {
  display: none;
}
/* 用户单元格 */
.cell-user {
  display: flex;
  align-items: center;
  gap: 10px;
  min-width: 0;
}
.avatar {
  width: 34px;
  height: 34px;
  flex: none;
  border-radius: 50%;
  display: grid;
  place-items: center;
  background: var(--primary-light);
  color: var(--primary-deep);
  font-size: 12.5px;
  font-weight: 650;
}
.avatar--black {
  background: var(--err-bg);
  color: var(--err-text);
}
.cell-user__txt {
  min-width: 0;
}
.cell-user__name {
  font-weight: 600;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  max-width: 240px;
}
.cell-user__id {
  margin-top: 1px;
  font-size: 11.5px;
  color: var(--muted);
}
.cell-ops {
  display: inline-flex;
  gap: 5px;
  white-space: nowrap;
}
.dim {
  opacity: 0.55;
}
/* 编辑表单 */
.form-grid {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 12px 16px;
  margin-bottom: 16px;
}
.flags {
  display: flex;
  flex-direction: column;
  gap: 8px;
  margin-bottom: 16px;
}
.flags__label {
  font-size: 12.5px;
  font-weight: 600;
  color: var(--text);
}
.flags__list {
  display: flex;
  flex-wrap: wrap;
  gap: 8px;
}
.flags__item {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  padding: 7px 11px;
  border: 1px solid var(--line);
  border-radius: 9px;
  font-size: 13px;
  cursor: pointer;
  background: #fff;
  transition:
    border-color 150ms var(--ease-out),
    background 150ms var(--ease-out);
}
.flags__item input {
  accent-color: var(--primary);
}
.flags__item.disabled {
  opacity: 0.55;
  cursor: not-allowed;
  background: var(--surface-2);
}
.face-upload {
  display: flex;
  flex-direction: column;
  gap: 8px;
  padding: 14px;
  margin-bottom: 16px;
  border: 1px solid var(--line);
  border-radius: 12px;
  background: var(--surface-2);
}
.face-upload__head {
  display: flex;
  align-items: baseline;
  gap: 8px;
}
.face-upload__title {
  font-size: 13px;
  font-weight: 600;
}
.face-upload__row {
  display: flex;
  align-items: center;
  gap: 10px;
  flex-wrap: wrap;
}
.face-upload__preview {
  width: 64px;
  height: 64px;
  object-fit: cover;
  border-radius: 9px;
  border: 1px solid var(--line);
}
.hidden-input {
  display: none;
}
.ic-bind {
  display: flex;
  flex-direction: column;
  gap: 6px;
}
.ops {
  display: flex;
  gap: 8px;
  margin-bottom: 8px;
}
.ops-note {
  margin: 0;
}
@media (pointer: coarse) {
  .flags__item {
    min-height: 44px;
  }
}
@media (max-width: 700px) {
  .page-head {
    align-items: flex-start;
    flex-direction: column;
  }
  .form-grid {
    grid-template-columns: 1fr;
  }
  .cell-user__name {
    max-width: 150px;
  }
  .toolbar {
    flex-wrap: wrap;
  }
  .mobile-hint {
    display: inline;
  }
}
</style>