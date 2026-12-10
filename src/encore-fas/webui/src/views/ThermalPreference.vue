<template>
  <div class="page flex flex-col bg-background">
    <header class="max-w-3xl w-full mx-auto flex items-center gap-4 p-5">
      <button @click="$router.back()" aria-label="Back"><ArrowLeft class="w-6 h-6" /></button>
      <h1 class="text-xl font-semibold">{{ $t('pixel.thermal_profile') }}</h1>
    </header>
    <div class="max-w-3xl w-full mx-auto p-5 space-y-4">
      <p class="text-on-surface-variant leading-relaxed">{{ $t('pixel.thermal_profile_desc') }}</p>

      <div class="bg-surface-container rounded-2xl p-4 space-y-2 text-sm">
        <div class="flex justify-between">
          <span class="text-on-surface-variant">{{ $t('pixel.thermal') }}</span>
          <span>{{ $t(`pixel.thermal_${homeStore.thermalStatus}`) }}</span>
        </div>
        <div v-if="homeStore.thermalMode" class="flex justify-between">
          <span class="text-on-surface-variant">{{ $t('pixel.thermal_active_mode') }}</span>
          <span>{{ $t(`pixel.thermal_mode_${homeStore.thermalMode}`) }}</span>
        </div>
        <div v-if="pendingReboot" class="flex justify-between text-primary">
          <span>{{ $t('pixel.thermal_next_mode') }}</span>
          <span>{{ $t(`pixel.thermal_mode_${selected}`) }}</span>
        </div>
        <p v-if="homeStore.thermalReason" class="text-xs text-red-500 break-all pt-1">
          {{ homeStore.thermalReason }}
        </p>
      </div>

      <div class="space-y-3">
        <button
          v-for="option in options"
          :key="option"
          type="button"
          :disabled="busy"
          @click="choose(option)"
          class="w-full text-left bg-surface-container rounded-2xl p-4 flex items-center justify-between gap-4 border transition-colors"
          :class="selected === option ? 'border-primary bg-primary/10' : 'border-transparent'"
        >
          <div>
            <h2 class="text-sm font-medium text-on-surface">{{ $t(`pixel.thermal_mode_${option}`) }}</h2>
            <p class="text-xs text-on-surface-variant mt-1">{{ $t(`pixel.thermal_mode_${option}_desc`) }}</p>
          </div>
          <span v-if="selected === option" class="text-primary font-semibold">✓</span>
        </button>
      </div>

      <div v-if="pendingReboot" class="bg-secondary-container text-on-secondary-container rounded-2xl p-4 flex items-center justify-between gap-4">
        <span class="text-sm">{{ $t('toast.reboot_to_apply') }}</span>
        <button
          type="button"
          :disabled="busy"
          @click="reboot"
          class="px-4 py-2 rounded-xl bg-primary text-on-primary text-xs font-medium shrink-0"
        >
          {{ $t('reboot_modal.reboot') }}
        </button>
      </div>

      <p v-if="error" role="alert" class="text-red-500 text-sm break-words">{{ error }}</p>
      <p v-else-if="busy || saved" role="status" class="text-sm text-primary">
        {{ $t(busy ? 'pixel.saving' : 'pixel.saved') }}
      </p>
    </div>
  </div>
</template>

<script setup>
import { ref, computed, onActivated } from 'vue'
import { useI18n } from 'vue-i18n'
import { useHomeStore } from '@/stores/Home'
import * as KernelSU from '@/helpers/KernelSU'
import ArrowLeft from '@/components/icons/ArrowLeft.vue'

const { t } = useI18n()
const homeStore = useHomeStore()
const options = ['game', 'stock']
const selected = ref('game')
const busy = ref(false)
const saved = ref(false)
const error = ref('')

const pendingReboot = computed(
  () => !!homeStore.thermalMode && selected.value !== homeStore.thermalMode,
)

onActivated(async () => {
  saved.value = false
  error.value = ''
  await homeStore.getServiceState()
  if (options.includes(homeStore.thermalNext)) selected.value = homeStore.thermalNext
  else if (options.includes(homeStore.thermalMode)) selected.value = homeStore.thermalMode
})

async function choose(mode) {
  if (busy.value) return
  busy.value = true
  saved.value = false
  error.value = ''
  try {
    await KernelSU.setThermalMode(mode)
    selected.value = mode
    await homeStore.getServiceState()
    saved.value = true
  } catch (e) {
    error.value = t('pixel.save_error') + ' ' + e.message
  } finally {
    busy.value = false
  }
}

async function reboot() {
  if (busy.value) return
  busy.value = true
  try {
    await KernelSU.rebootDevice()
  } catch (e) {
    error.value = e.message
    busy.value = false
  }
}
</script>
