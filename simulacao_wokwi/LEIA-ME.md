# Simulação no Wokwi – ESP32 + AD8232 (chip simulado) + LED + buzzer + MQTT

O Wokwi não possui o AD8232. Por isso, este projeto inclui um chip personalizado
(`ad8232.chip.c` + `ad8232.chip.json`) que gera um sinal de ECG sintético na saída
OUTPUT, com controles de BPM, eletrodo solto e ruído.

## Como montar no Wokwi
1. Acesse https://wokwi.com, faça login e crie um projeto **ESP32** (Arduino).
2. Na aba `sketch.ino`, apague tudo e cole o conteúdo de `sketch.ino`.
3. Na aba `diagram.json`, apague tudo e cole o conteúdo de `diagram.json`.
4. Clique na setinha ao lado das abas → **New file…** → crie `libraries.txt` e cole o conteúdo.
5. Crie também `ad8232.chip.json` e `ad8232.chip.c` e cole os conteúdos.
   (Os nomes precisam ser exatamente esses: o diagrama usa o tipo `chip-ad8232`.)
6. Clique em ▶ (Start). Na primeira vez o chip e as bibliotecas são compilados (demora um pouco).
7. Se os fios ficarem embaralhados, arraste as peças para organizar; as ligações continuam valendo.

## Como usar durante a simulação
- Clique no chip **AD8232** para abrir os controles:
  - **Frequência cardíaca (BPM)**: mude para 40 ou 140 para disparar o alerta (LED + buzzer).
  - **Eletrodo solto**: coloque 1 para simular eletrodo desconectado.
  - **Ruído**: aumenta o ruído do sinal.
- O Monitor Serial mostra a conexão ao Wi-Fi `Wokwi-GUEST`, ao broker e o JSON publicado.
- Abra o cliente MQTT web da HiveMQ (https://www.hivemq.com/demos/websocket-client/), conecte em `broker.hivemq.com` e assine
  `mackenzie/victoria/cardio/#`. Publique `LED_ON`, `BUZZER_ON`, `LED_OFF`, `BUZZER_OFF`, `AUTO`
  em `mackenzie/victoria/cardio/cmd` para controlar os atuadores remotamente.
- O script `medir_latencia.py` também funciona com a simulação.

Observação: no simulador os tempos medidos incluem a latência do próprio Wokwi
(o ESP32 simulado acessa a Internet por um gateway), então deixe isso claro no artigo.
