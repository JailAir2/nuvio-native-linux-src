// Rich Presence pelo cano local do app do Discord (Linux/desktop).
//
// Por que este caminho: o fluxo do Social SDK (discord.c) precisa que o Discord
// libere o device grant para o app, e hoje ele responde "Invalid client id"
// para qualquer app comum. No desktop, o app do Discord escuta em um soquete
// unix e qualquer app fala com ele usando SO o application id - sem login, sem
// token, sem permissao de ninguem.
//
// O protocolo e o do Discord RPC: um frame com 8 bytes de cabecalho
// (op em LE, tamanho em LE) e JSON depois. op 0 = handshake, op 1 = comando.
#ifndef NV_DISCORDIPC_H
#define NV_DISCORDIPC_H

// 1 quando o soquete do Discord abriu e o handshake foi respondido.
int discipc_vivo(void);

// Tenta abrir o soquete e fazer o handshake. 1 = conectado. Barato o bastante
// para ser chamado de vez em quando sem nada aberto.
int discipc_conectar(const char *clientId);

void discipc_fechar(void);

// Manda a atividade. valido = 0 limpa a presenca. Os textos ja vem prontos; o
// relogio vai em ms de epoca e 0 = sem relogio.
int discipc_atividade(int valido, const char *detalhes, const char *estado,
                      long long ini, long long fim, const char *arte,
                      const char *arteTxt);

#endif
