// Copy file nay thanh secrets.h (cung thu muc) roi dien thong tin Firebase cua ban.
// Thong tin Firebase cua ban. File secrets.h KHONG duoc dua len git (.gitignore).
// Host: Firebase Console > Realtime Database (KHONG co "https://", KHONG co "/" o cuoi)
// Auth: Project Settings > Service accounts > Database secrets
#pragma once
#define FIREBASE_HOST "ten-project-default-rtdb.asia-southeast1.firebasedatabase.app"
#define FIREBASE_AUTH "DATABASE_SECRET_CUA_BAN"

// Thong bao Telegram (tuy chon) - xem README muc "Thong bao Telegram".
// Token: nhan /newbot cho @BotFather. Chat ID: nhan /start roi /id cho bot cua ban.
// De trong cung duoc: nhap tren dashboard (tab Cai dat), khong can nap lai code.
#define TELEGRAM_BOT_TOKEN ""
#define TELEGRAM_CHAT_ID   ""
// Mang chan api.telegram.org thi doi sang host proxy chuyen tiep Bot API:
// #define TELEGRAM_API_HOST "api.telegram.org"
