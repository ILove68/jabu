# jabu/ws: WebSocket

```
import jabu/ws
```

WebSocket é uma conexão que fica aberta, onde os dois lados mandam mensagens quando quiserem. É o que bots de Discord, chats e jogos online usam.

## Conectando e conversando

```
import jabu/ws

fn main() {
    let conexao = ws.connect("wss://exemplo.com/socket", {}) catch e {
        print("não conectou: {e}")
        return
    }

    ws.send(conexao, "oi") catch e {
        print(e)
        return
    }

    let msg = ws.receive(conexao, 5000) catch e {
        print("caiu: {e}")
        return
    }
    if msg.kind == "text" {
        print("chegou: {msg.text}")
    }

    ws.close(conexao)
}
```

## Esperando mensagens

`ws.receive(conexao, tempo)` espera no máximo esse tempo, em milissegundos. O `kind` da resposta diz o que aconteceu:

| `msg.kind` | Quer dizer |
|---|---|
| `"text"` | chegou uma mensagem, ela está em `msg.text` |
| `"timeout"` | não chegou nada nesse tempo |
| `"close"` | o servidor fechou: o código está em `msg.code` e o motivo em `msg.text` |

O `"timeout"` é o que deixa você fazer outras coisas enquanto espera. Muitos servidores pedem um sinal de vida de tempos em tempos, e dá pra fazer assim:

```
var proximo = time.now() + 30000
while true {
    let falta = proximo - time.now()
    let msg = ws.receive(conexao, falta) catch e {
        print("caiu: {e}")
        return
    }
    if msg.kind == "timeout" {
        ws.send(conexao, "ping") catch e {
            return
        }
        proximo = time.now() + 30000
    } else if msg.kind == "close" {
        print("fechou: {msg.code} {msg.text}")
        return
    } else {
        print(msg.text)
    }
}
```

## Cabeçalhos

O segundo parâmetro do `connect` vai junto no pedido de conexão. Serve pra token, por exemplo:

```
let conexao = ws.connect("wss://exemplo.com/socket", {"Authorization": "Bearer {token}"}) catch e {
    print(e)
    return
}
```

## Tudo do jabu/ws

| Função | O que faz |
|---|---|
| `ws.connect(url, cabeçalhos)` | abre a conexão (`ws://` ou `wss://`) |
| `ws.send(conexao, texto)` | manda uma mensagem |
| `ws.receive(conexao, ms)` | espera uma mensagem |
| `ws.close(conexao)` | fecha |

O `ws://` funciona direto. Pro `wss://` (com criptografia), a Jabu usa o que o sistema já tem: no Windows o próprio Windows, e no Linux o OpenSSL, que já vem instalado quase sempre. Se não tiver, a mensagem de erro diz o comando pra instalar (`sudo apt install libssl3`, ou `pkg install openssl` no Termux).

Os pings do servidor são respondidos sozinhos enquanto você espera no `receive`.
