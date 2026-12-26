/* The kinds of apps and the community's lists behind them (rules/app-*), behind 分流.
 * SPDX-License-Identifier: MIT */
#pragma once
#define NCAT 10
static const struct { const char *id, *name, *files; } CAT[NCAT] = {       /* in the order the rules are tried */
    { "bank", "网银支付", "app-category-bank-cn.mrs app-unionpay.mrs app-own-bank.txt" },
    { "download", "下载和系统更新", "app-category-game-platforms-download.mrs app-apple-update.mrs app-own-download.txt" },
    { "chat", "聊天和视频会议", "app-category-communication.mrs app-telegram.mrs app-whatsapp.mrs app-zoom.mrs app-dingtalk.mrs app-own-chat.txt" },
    { "short", "短视频和直播", "app-douyin.mrs app-kuaishou.mrs app-tiktok.mrs app-huya.mrs app-douyu.mrs app-xiaohongshu.mrs" },
    { "game", "游戏", "app-category-games.mrs app-category-games-cn.mrs" },
    { "video_cn", "国内视频", "app-category-media-cn.mrs app-bilibili.mrs app-iqiyi.mrs app-youku.mrs" },
    { "video", "海外视频", "app-youtube.mrs app-netflix.mrs app-disney.mrs app-hbo.mrs app-primevideo.mrs app-twitch.mrs" },
    { "ai", "海外 AI", "app-category-ai-cn.mrs" },
    { "cn", "国内应用", "" },      /* after the kinds: China by its names and addresses (geosite-cn, geoip-cn) */
    { "intl", "国外应用", "" },    /* everything else */
};
#define K_AI 7
#define K_CN 8
#define K_INTL 9
