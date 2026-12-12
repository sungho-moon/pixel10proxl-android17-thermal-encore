<template>
  <div class="page home-page h-full flex flex-col">
    <!-- Header -->
    <div class="sticky top-0 z-10 bg-background">
      <div class="max-w-3xl mx-auto p-5 pb-3">
        <div class="flex justify-between items-center text-on-surface">
          <h1 class="text-xl font-semibold">{{ $t('home_page.title') }}</h1>
        </div>
      </div>
    </div>

    <!-- Scrollable Content -->
    <div class="scrollbar-hidden pb-safe-nav flex-1 min-h-0 overflow-y-scroll">
      <div class="max-w-3xl mx-auto p-5 py-1">
        <!-- Daemon Status -->
        <div
          class="bg-secondary-container mb-4 p-4 rounded-xl flex items-center justify-between text-on-secondary-container"
        >
          <img
            :src="homeStore.logoImage"
            class="mx-2 w-22 h-22"
            alt="Encore Logo"
            rel="preload"
            tabindex="0"
          />
          <div class="flex-1 flex flex-col px-3">
            <span class="text-lg font-semibold">{{ daemonStatusText }}</span>
            <span class="text-xs pt-1 block">{{ daemonPidText }}</span>
          </div>
        </div>

        <!-- Device & Module Info -->
        <div class="bg-surface-container mb-4 p-4 rounded-xl text-on-surface">
          <div class="py-2 px-2 flex items-start gap-4">
            <StarIcon class="text-primary mt-2 shrink-0" />
            <div>
              <h3 class="text-sm font-medium text-on-surface">
                {{ $t('home_page.info_card.module') }}
              </h3>
              <span class="allow-copy text-xs text-on-surface-variant block mt-1">{{
                displayValue(homeStore.moduleVersion)
              }}</span>
            </div>
          </div>

          <div class="py-2 px-2 flex items-start gap-4">
            <StarlyGear class="text-primary mt-2 shrink-0" />
            <div>
              <h3 class="text-sm font-medium text-on-surface">
                {{ $t('home_page.info_card.profile') }}
              </h3>
              <span class="allow-copy text-xs text-on-surface-variant block mt-1">{{
                currentProfileText
              }}</span>
            </div>
          </div>

          <div class="py-2 px-2 flex items-start gap-4">
            <ConsoleIcon class="text-primary mt-2 shrink-0" />
            <div>
              <h3 class="text-sm font-medium text-on-surface">
                {{ $t('home_page.info_card.kernel') }}
              </h3>
              <span class="allow-copy text-xs text-on-surface-variant block mt-1">{{
                displayValue(homeStore.kernelVersion)
              }}</span>
            </div>
          </div>

          <div class="py-2 px-2 flex items-start gap-4">
            <ChipsetIcon class="text-primary mt-2 shrink-0" />
            <div>
              <h3 class="text-sm font-medium text-on-surface">
                {{ $t('home_page.info_card.chipset') }}
              </h3>
              <span class="allow-copy text-xs text-on-surface-variant block mt-1">{{
                displayValue(homeStore.chipsetName)
              }}</span>
            </div>
          </div>

          <div class="py-2 px-2 flex items-start gap-4">
            <AndroidIcon class="text-primary mt-2 shrink-0" />
            <div>
              <h3 class="text-sm font-medium text-on-surface">
                {{ $t('home_page.info_card.androidSDK') }}
              </h3>
              <span class="allow-copy text-xs text-on-surface-variant block mt-1">{{
                displayValue(homeStore.androidSDK)
              }}</span>
            </div>
          </div>
        </div>

        <div class="bg-surface-container mb-4 p-5 rounded-xl text-on-surface space-y-4">
          <div><p class="text-xs text-on-surface-variant">{{ $t('pixel.foreground_game') }}</p><p class="text-sm break-all allow-copy mt-1">{{ homeStore.foregroundPackage || homeStore.packageName || '—' }}</p></div>
          <div class="flex justify-between"><span>{{ $t('pixel.live_fps') }}</span><span class="tabular-nums">{{ homeStore.liveFps ? `${homeStore.liveFps.toFixed(1)}${homeStore.targetFps ? ` / ${homeStore.targetFps}` : ''} FPS` : '—' }}</span></div>
          <div class="flex justify-between"><span>{{ $t('pixel.fas') }}</span><span>{{ homeStore.fasDisabled ? $t('common.disabled') : $t('common.enabled') }}</span></div>
          <div class="flex justify-between"><span>{{ $t('pixel.fas_rs_advisor') }}</span><span>{{ homeStore.fasAdvisorDisabled ? $t('common.disabled') : $t('common.enabled') }}</span></div>
          <div class="flex justify-between"><span>{{ $t('pixel.thread_escort') }}</span><span>{{ homeStore.threadEscortDisabled ? $t('common.disabled') : $t('common.enabled') }}</span></div>
          <div class="flex justify-between"><span>{{ $t('pixel.uclamp_cap') }}</span><span class="tabular-nums">{{ homeStore.uclampCapDisabled ? $t('common.disabled') : `${$t('common.enabled')} · ${homeStore.topAppUclampMax}` }}</span></div>
          <div class="flex justify-between"><span>{{ $t('pixel.fas_ready') }}</span><span>{{ homeStore.fasReady ? $t('common.enabled') : $t('common.disabled') }}</span></div>
          <div class="flex justify-between"><span>{{ $t('pixel.fas_level') }}</span><span>{{ homeStore.fasLevel >= 0 ? homeStore.fasLevel : '—' }}</span></div>
          <div>
            <div class="flex justify-between">
              <span>{{ $t('pixel.thermal') }}</span>
              <span>{{ $t(`pixel.thermal_${homeStore.thermalStatus}`) }}<template v-if="homeStore.thermalMode"> · {{ $t(`pixel.thermal_mode_${homeStore.thermalMode}`) }}</template></span>
            </div>
            <p v-if="homeStore.thermalNext && homeStore.thermalMode && homeStore.thermalNext !== homeStore.thermalMode" class="text-xs text-primary mt-1 text-right">
              {{ $t('pixel.thermal_pending_switch', { mode: $t(`pixel.thermal_mode_${homeStore.thermalNext}`) }) }}
            </p>
            <p v-if="homeStore.thermalReason" class="text-xs text-red-500 break-all mt-1">{{ homeStore.thermalReason }}</p>
          </div>
          <div class="flex justify-between"><span>{{ $t('pixel.battery') }}</span><span>{{ homeStore.batteryC || '—' }} °C</span></div>
          <div><p class="text-xs text-on-surface-variant">{{ $t('pixel.fps_policy') }}</p><p class="text-sm mt-1">{{ $t(homeStore.defaultDisabled ? 'pixel.fps_released' : 'pixel.fps_original') }}</p></div>
          <h2 class="text-sm font-medium">{{ $t('pixel.votes') }} · MHz</h2>
          <table class="w-full text-sm"><thead class="text-xs text-on-surface-variant"><tr><th></th><th>{{ $t('pixel.vote') }}</th><th>{{ $t('pixel.current') }}</th><th>{{ $t('pixel.maximum') }}</th></tr></thead>
            <tbody><tr v-for="node in homeStore.nodes" :key="node.name"><td class="py-2 whitespace-nowrap">{{ node.name }}</td><td v-for="(v,i) in node.values" :key="i" class="text-center tabular-nums">{{ v }}</td></tr></tbody>
          </table>
        </div>

        <div v-if="homeStore.matchHistory.length" class="bg-surface-container mb-4 p-5 rounded-xl text-on-surface space-y-3">
          <h2 class="text-sm font-medium">{{ $t('pixel.recent_matches') }}</h2>
          <div v-for="(m, idx) in homeStore.matchHistory" :key="idx" class="border-t border-outline-variant/30 pt-3 first:border-t-0 first:pt-0 text-xs space-y-1">
            <div class="flex justify-between gap-2">
              <span class="font-medium text-on-surface truncate">{{ m.package }}</span>
              <span class="text-on-surface-variant shrink-0 tabular-nums">{{ Math.round(m.duration_s) }}s</span>
            </div>
            <div class="flex flex-wrap gap-x-3 gap-y-1 text-on-surface-variant tabular-nums">
              <span>{{ $t('pixel.match_fps', { avg: m.avg_fps, min: m.min_fps, target: m.target_fps }) }}</span>
              <span>{{ $t('pixel.match_temp', { temp: m.max_temp_c }) }}</span>
              <span v-if="m.lite_pct > 0">Lite {{ m.lite_pct }}%</span>
              <span v-if="m.charging">⚡</span>
            </div>
          </div>
        </div>
        <!-- GitHub Repository & Docs -->
        <RippleComponent
          @click="handleGuideClick"
          tabindex="0"
          class="cursor-pointer text-on-surface bg-surface-container mb-4 p-4 py-5 rounded-xl w-full"
        >
          <h2 class="text-sm font-medium px-2 mb-1 relative z-10">
            {{ $t('home_page.learn_encore.title') }}
          </h2>
          <p class="text-sm text-on-surface-variant px-2 mb-1 relative z-10">
            {{ $t('home_page.learn_encore.description') }}
          </p>
        </RippleComponent>

        <!-- Upstream Open-Source Credits -->
        <RippleComponent
          @click="handleCreditsClick"
          tabindex="0"
          class="cursor-pointer text-on-surface bg-surface-container mb-4 p-4 py-5 rounded-xl w-full"
        >
          <h2 class="text-sm font-medium px-2 mb-1 relative z-10">
            {{ $t('home_page.support_button.title') }}
          </h2>
          <p class="text-sm text-on-surface-variant px-2 mb-1 relative z-10">
            {{ $t('home_page.support_button.description') }}
          </p>
        </RippleComponent>
      </div>
    </div>
  </div>
</template>

<script setup>
import { onActivated, onDeactivated, onUnmounted, computed } from 'vue'
import { useHomeStore } from '@/stores/Home'
import * as KernelSU from '@/helpers/KernelSU'
import { useI18n } from 'vue-i18n'

import RippleComponent from '@/components/ui/Ripple.vue'
import StarIcon from '@/components/icons/Star.vue'
import StarlyGear from '@/components/icons/StarlyGear.vue'
import ConsoleIcon from '@/components/icons/Console.vue'
import ChipsetIcon from '@/components/icons/Chipset.vue'
import AndroidIcon from '@/components/icons/Android.vue'

const { t } = useI18n()
const homeStore = useHomeStore()

// Helper function to display values with proper i18n
function displayValue(value) {
  if (value === 'unknown' || !value) {
    return t('common.unknown')
  }
  return value
}

// Computed properties for translated text
const daemonStatusText = computed(() => {
  const status = homeStore.daemonStatusRaw
  if (status === 'loading') return t('common.loading')
  return t(`home_page.status_card.${status}`)
})

const daemonPidText = computed(() => {
  const status = homeStore.daemonStatusRaw
  if (status === 'running' && homeStore.daemonPidRaw) {
    return t('home_page.status_card.daemonPID', { pid: homeStore.daemonPidRaw })
  } else if (status === 'stopped') {
    return t('home_page.status_card.daemon_inactive')
  } else if (status === 'error' && homeStore.daemonError) {
    return homeStore.daemonError
  }
  return t('home_page.status_card.loading_daemon')
})

const currentProfileText = computed(() => {
  const profileKey = homeStore.currentProfileRaw
  if (profileKey === 'unknown' || !profileKey) return t('common.unknown')

  // Check if translation exists, fallback to raw key
  const translation = t(`pixel.${profileKey}`)
  return translation !== `pixel.${profileKey}` ? translation : profileKey
})

onActivated(async () => {
  await homeStore.initializeData()
})

onDeactivated(() => homeStore.stopProfileMonitoring())

onUnmounted(() => {
  homeStore.stopProfileMonitoring()
  homeStore.stopDaemonMonitoring()
})

function handleGuideClick() {
  KernelSU.openWebsite('https://github.com/sungho-moon/pixel10proxl-android17-thermal-encore')
}

function handleCreditsClick() {
  KernelSU.openWebsite('https://github.com/Rem01Gaming/encore')
}
</script>
