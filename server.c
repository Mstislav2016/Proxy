#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <time.h>

char active_key[13];
char active_sni[128];

// Дешифровка Shadow (XOR -> UnShift -> NOT)
void shadow_decrypt(unsigned char* data, int len, const char* key) {
    int k_len = strlen(key);
    for (int i = 0; i < len; i++) {
        unsigned char b = data[i] ^ key[i % k_len]; // XOR обратно
        b = (b >> 3) | (b << 5); // UnShift
        data[i] = ~b; // NOT обратно
    }
}

int main() {
    srand(time(0));
    // Генерируем ключ
    static const char charset[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    for (int i = 0; i < 12; i++) active_key[i] = charset[rand() % 36];
    active_key[12] = '\0';

    printf("Enter Custom SNI (empty for dzen.ru): ");
    fgets(active_sni, 128, stdin);
    active_sni[strcspn(active_sni, "\n")] = 0;
    if(strlen(active_sni) < 2) strcpy(active_sni, "dzen.ru");

    char ip[32]; FILE *f = popen("curl -s ifconfig.me", "r"); fgets(ip, 32, f); pclose(f);
    printf("\n\033[1;32mREADY FOR CLIENT CONFIG:\033[0m\n");
    printf("\033[1;33m%s | KEY:%s | SNI:%s\033[0m\n\n", ip, active_key, active_sni);

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {AF_INET, htons(443), INADDR_ANY};
    int opt = 1; setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, 4);
    bind(srv, (struct sockaddr*)&addr, sizeof(addr));
    listen(srv, 50);

    while(1) {
        struct sockaddr_in c_addr; socklen_t c_sz = sizeof(c_addr);
        int cli = accept(srv, (struct sockaddr*)&c_addr, &c_sz);
        unsigned char buf[1024];
        int n = recv(cli, buf, 1024, 0);

        // Проверка TLS Client Hello (0x16 0x03 0x01)
        if (n > 43 && buf[0] == 0x16 && buf[5] == 0x01) {
            unsigned char mark[32]; memcpy(mark, buf + 11, 32);
            shadow_decrypt(mark, 32, active_key);
            
            if (strstr((char*)mark, "SHADOW")) {
                printf("[+] Authenticated Shadow Session: %s\n", inet_ntoa(c_addr.sin_addr));
                // Ответ Server Hello
                unsigned char hello[] = {0x16, 0x03, 0x01, 0x00, 0x4D, 0x02, 0x00, 0x00, 0x49, 0x03, 0x03, 0xDE, 0xAD, 0xBE, 0xEF};
                send(cli, hello, sizeof(hello), 0);
                
                // Прием "мусорного" трафика (имитация работы)
                while(recv(cli, buf, 1024, 0) > 0);
            }
        }
        close(cli);
    }
    return 0;
}