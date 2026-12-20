import './style.css';
import { invoke } from '@tauri-apps/api/core';
import { getCurrentWindow } from '@tauri-apps/api/window';

interface Status {
  last_sort: string | null;
  pet_visible: boolean;
  ollama_online: boolean;
  model_available: boolean;
}

const app = document.querySelector<HTMLDivElement>('#app')!;

app.innerHTML = `
  <div class="pet" id="pet" title="拖动我，点击对话">
    <div class="pet-face">
      <div class="eye left"></div>
      <div class="eye right"></div>
      <div class="mouth"></div>
    </div>
    <div class="bubble" id="bubble" hidden></div>
    <input class="chat-input" id="chat-input" placeholder="说点什么…" hidden />
  </div>
`;

const pet = document.querySelector<HTMLDivElement>('#pet')!;
const bubble = document.querySelector<HTMLDivElement>('#bubble')!;
const win = getCurrentWindow();

// 拖动窗口：在宠物主体上按住移动
let dragging = false;
let moved = false;
pet.addEventListener('pointerdown', (e) => {
  dragging = true;
  moved = false;
  pet.setPointerCapture(e.pointerId);
});
pet.addEventListener('pointermove', (e) => {
  if (!dragging) return;
  if (Math.abs(e.movementX) + Math.abs(e.movementY) > 1) moved = true;
  void win.startDragging();
});
pet.addEventListener('pointerup', () => {
  dragging = false;
  if (!moved) void onPetClick();
});

async function onPetClick() {
  try {
    const status = await invoke<Status>('get_status');
    const last = status.last_sort ? new Date(status.last_sort).toLocaleString('zh-CN') : '尚未整理';
    const ai = status.ollama_online
      ? status.model_available
        ? '本地模型就绪'
        : 'Ollama 在线但模型缺失'
      : 'Ollama 离线（规则式回复）';
    showBubble(`上次整理：${last}\n${ai}\n输入框可以和我聊天 🐾`);
    chatInput.hidden = false;
    chatInput.focus();
  } catch (e) {
    showBubble(`状态读取失败：${String(e)}`);
  }
}

const chatInput = document.querySelector<HTMLInputElement>('#chat-input')!;

chatInput.addEventListener('keydown', async (e) => {
  if (e.key !== 'Enter') return;
  const text = chatInput.value.trim();
  if (!text) return;
  chatInput.value = '';
  showBubble('思考中…');
  try {
    const reply = await invoke<string>('chat', { message: text });
    showBubble(reply);
  } catch (err) {
    showBubble(`对话失败：${String(err)}`);
  }
});

function showBubble(text: string) {
  bubble.textContent = text;
  bubble.hidden = false;
  window.setTimeout(() => {
    bubble.hidden = true;
  }, 6000);
}
