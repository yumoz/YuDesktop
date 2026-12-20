//! 本地 Ollama 客户端：探测服务可用性并做简单对话。
//!
//! 服务不可用或模型缺失时，上层应降级为规则式回复（见 fallback_reply）。

use serde::{Deserialize, Serialize};

const OLLAMA_BASE: &str = "http://127.0.0.1:11434";
pub const DEFAULT_MODEL: &str = "deepseek-r1:1.5b-8k";

#[derive(Debug, Clone, Serialize)]
struct ChatRequest {
    model: String,
    messages: Vec<ChatMessage>,
    stream: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
struct ChatMessage {
    role: String,
    content: String,
}

#[derive(Debug, Clone, Deserialize)]
struct ChatResponse {
    message: ChatMessage,
}

#[derive(Debug, Clone, Deserialize)]
struct TagsResponse {
    models: Vec<TagItem>,
}

#[derive(Debug, Clone, Deserialize)]
struct TagItem {
    name: String,
}

/// 探测 Ollama 是否在线，并返回是否存在指定模型。
pub async fn probe(model: &str) -> Result<bool, String> {
    let client = reqwest::Client::builder()
        .timeout(std::time::Duration::from_secs(3))
        .build()
        .map_err(|e| e.to_string())?;

    let resp = client
        .get(format!("{}/api/tags", OLLAMA_BASE))
        .send()
        .await
        .map_err(|e| format!("Ollama 不可达: {}", e))?;

    if !resp.status().is_success() {
        return Err(format!("Ollama 返回 {}", resp.status()));
    }

    let tags: TagsResponse = resp.json().await.map_err(|e| e.to_string())?;
    Ok(tags.models.iter().any(|m| m.name == model))
}

/// 发送一条消息并返回回复内容。
pub async fn chat(message: &str, model: &str) -> Result<String, String> {
    let client = reqwest::Client::builder()
        .timeout(std::time::Duration::from_secs(10))
        .build()
        .map_err(|e| e.to_string())?;

    let req = ChatRequest {
        model: model.to_string(),
        messages: vec![ChatMessage {
            role: "user".to_string(),
            content: message.to_string(),
        }],
        stream: false,
    };

    let resp = client
        .post(format!("{}/api/chat", OLLAMA_BASE))
        .json(&req)
        .send()
        .await
        .map_err(|e| format!("请求 Ollama 失败: {}", e))?;

    if !resp.status().is_success() {
        return Err(format!("Ollama 返回 {}", resp.status()));
    }

    let data: ChatResponse = resp.json().await.map_err(|e| e.to_string())?;
    Ok(data.message.content)
}

/// 离线降级：规则式回复（完全本地、零依赖）。
pub fn fallback_reply(message: &str, last_sort: Option<&str>) -> String {
    let m = message.trim();
    if m.contains("整理") {
        "我暂时连不上本地模型，但整理功能可以照常用托盘菜单执行 🐾".to_string()
    } else if m.contains("状态") || m.contains("忙") {
        match last_sort {
            Some(t) => format!("上次整理：{}。我现在很好～", t),
            None => "还没整理过桌面呢，要试试吗？".to_string(),
        }
    } else if m.contains("你好") || m.contains("hi") {
        "你好呀！我是 YuDesktop 的小宠物 🐾".to_string()
    } else {
        "（离线模式）我可以帮你整理桌面、查看状态。连上本地 Ollama 后就能自由聊天啦。".to_string()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn fallback_covers_keywords() {
        assert!(fallback_reply("整理桌面", None).contains("整理"));
        assert!(fallback_reply("你好", None).contains("你好"));
        assert!(fallback_reply("随便说说", Some("2026-12-20")).contains("离线"));
    }
}
