<template>
  <div id="app" class="copy-protected min-h-screen flex flex-col bg-background text-on-background overflow-hidden">
    <main class="main-content flex-1 md:ml-20 overflow-hidden relative">
      <router-view v-slot="{ Component, route }">
        <transition :name="transitionName" @after-enter="onAfterEnter">
          <keep-alive>
            <component :is="Component" :key="route.path" ref="pageComponent" />
          </keep-alive>
        </transition>
      </router-view>
    </main>
    <Navigation />
    <Teleport to="body">
      <div
        v-if="languageStore.needsLanguagePrompt"
        role="dialog"
        aria-modal="true"
        aria-label="Choose Language / 选择语言"
        style="z-index: 9999"
        class="fixed inset-0 flex items-center justify-center bg-black/60 p-5"
      >
        <div class="w-full max-w-sm max-h-[85vh] overflow-y-auto rounded-3xl bg-surface-container-high text-on-surface p-6 shadow-2xl space-y-4">
          <div class="space-y-1">
            <h2 class="text-lg font-semibold">选择语言 / Choose Language</h2>
            <p class="text-xs text-on-surface-variant">
              随时可在设置中修改 · You can change this anytime in Settings
            </p>
          </div>

          <div class="space-y-2.5">
            <button
              type="button"
              :disabled="pickingLanguage"
              @click="chooseInitialLanguage('zh_CN')"
              class="w-full rounded-2xl px-4 py-3.5 text-left flex items-center justify-between transition-colors"
              :class="languageStore.currentLanguage === 'zh_CN' ? 'bg-primary text-on-primary font-semibold' : 'bg-surface-container text-on-surface hover:bg-surface-container-highest'"
            >
              <span>中文 (简体)</span>
              <span class="text-xs opacity-80">Simplified Chinese</span>
            </button>

            <button
              type="button"
              :disabled="pickingLanguage"
              @click="chooseInitialLanguage('en')"
              class="w-full rounded-2xl px-4 py-3.5 text-left flex items-center justify-between transition-colors"
              :class="languageStore.currentLanguage === 'en' ? 'bg-primary text-on-primary font-semibold' : 'bg-surface-container text-on-surface hover:bg-surface-container-highest'"
            >
              <span>English</span>
              <span class="text-xs opacity-80">英文</span>
            </button>
          </div>

          <details class="pt-1">
            <summary class="text-xs text-on-surface-variant cursor-pointer select-none py-1">
              其他语言 / Other languages
            </summary>
            <div class="mt-2 max-h-40 overflow-y-auto space-y-1.5">
              <button
                type="button"
                :disabled="pickingLanguage"
                @click="chooseInitialLanguage('system')"
                class="w-full rounded-xl px-3.5 py-2.5 text-left text-sm bg-surface-container text-on-surface hover:bg-surface-container-highest transition-colors"
              >
                跟随系统 / Follow System
              </button>
              <button
                v-for="lang in extraLanguages"
                :key="lang.code"
                type="button"
                :disabled="pickingLanguage"
                @click="chooseInitialLanguage(lang.code)"
                class="w-full rounded-xl px-3.5 py-2.5 text-left text-sm bg-surface-container text-on-surface hover:bg-surface-container-highest transition-colors"
              >
                {{ lang.name }}
              </button>
            </div>
          </details>
        </div>
      </div>
    </Teleport>
  </div>
</template>

<script setup>
import { ref, computed, watch } from 'vue'
import { useRoute } from 'vue-router'
import { useLanguageStore } from '@/stores/Language'
import { detectBrowserLocale } from '@/helpers/Locales'
import Navigation from '@/components/ui/Navigation.vue'

const route = useRoute()
const languageStore = useLanguageStore()
const transitionName = ref('')
const pageComponent = ref(null)
const pickingLanguage = ref(false)

const extraLanguages = computed(() =>
  languageStore
    .getAvailableLanguages()
    .filter((l) => l.code !== 'zh_CN' && l.code !== 'en')
    .sort((a, b) => a.code.localeCompare(b.code)),
)

async function chooseInitialLanguage(code) {
  if (pickingLanguage.value) return
  pickingLanguage.value = true
  try {
    if (code === 'system') {
      await languageStore.setLanguage(detectBrowserLocale(), false)
    } else {
      await languageStore.setLanguage(code, true)
    }
  } finally {
    pickingLanguage.value = false
  }
}

// Define top-level routes that should NOT animate between each other
const topLevelRoutes = ['/', '/games', '/settings']

// Triggered when the enter transition finishes
const onAfterEnter = () => {
  if (pageComponent.value && typeof pageComponent.value.onPageReady === 'function') {
    pageComponent.value.onPageReady()
  }
}

watch(
  () => route.path,
  (to, from) => {
    // If moving between top-level pages, disable animation
    if (topLevelRoutes.includes(to) && topLevelRoutes.includes(from)) {
      transitionName.value = ''
      return
    }

    // If the 'to' path contains the 'from' path, we are going deeper (Opening Child)
    // Example: /settings -> /settings/lite_mode
    const isOpeningChild = to.startsWith(from === '/' ? '' : from) && to.length > from.length

    // If the 'from' path contains the 'to' path, we are going back (Closing Child)
    // Example: /settings/lite_mode -> /settings
    const isClosingChild = from.startsWith(to === '/' ? '' : to) && from.length > to.length

    if (isOpeningChild) {
      transitionName.value = 'page-open'
    } else if (isClosingChild) {
      transitionName.value = 'page-close'
    } else {
      transitionName.value = ''
    }
  },
)
</script>

<style>
.page-open-enter-active,
.page-open-leave-active,
.page-close-enter-active,
.page-close-leave-active {
  transition: all 150ms cubic-bezier(0.2, 0, 0, 1);
  position: absolute;
  width: 100%;
  top: var(--window-inset-top, 0px);
  bottom: 0;
  left: 0;
  will-change: transform, opacity;
  background-color: var(--color-background);
}

.page-open-enter-active {
  z-index: 2;
}

.page-open-leave-active {
  z-index: 1;
}

.page-open-leave-to {
  transform: translateX(-15%);
}

.page-open-enter-from {
  transform: translateX(15%);
  opacity: 0;
}

.page-open-enter-to {
  transform: translateX(0);
  opacity: 1;
}

.page-close-leave-active {
  z-index: 2;
}

.page-close-enter-active {
  z-index: 1;
}

.page-close-leave-from {
  transform: scale(1);
  opacity: 1;
}

.page-close-leave-to {
  transform: scale(0.95);
  opacity: 0;
}

.page-close-enter-from {
  transform: translateX(-15%);
}

.page-close-enter-to {
  transform: translateX(0);
}
</style>