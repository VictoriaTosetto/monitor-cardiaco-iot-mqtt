# Sistema IoT para Monitoramento de Frequência Cardíaca (ESP32 + AD8232 + MQTT)

Projeto final da disciplina de Internet das Coisas – Universidade Presbiteriana Mackenzie.
Autora: **Victoria Brizolla de Carvalho Tosetto**

> ⚠️ Protótipo acadêmico. **Não é equipamento médico** e não deve ser usado para diagnóstico.

## 1. O que o projeto faz

1. Três eletrodos adesivos captam o sinal elétrico do coração.
2. O módulo **AD8232** amplifica e filtra o sinal.
3. O **ESP32** lê o sinal a 250 Hz, detecta os batimentos e calcula a frequência cardíaca em BPM.
4. Uma vez por segundo, o ESP32 publica o BPM em um **broker MQTT** pela Internet (Wi-Fi, TCP/IP).
5. Quando o BPM sai da faixa configurada (padrão: 50–120 BPM), o ESP32 liga o **LED** e o **buzzer** e publica um alerta.
6. Pelo tópico de comandos, qualquer cliente MQTT pode ligar ou desligar o LED e o buzzer remotamente.

O sistema foi implementado e validado no simulador **[Wokwi](https://wokwi.com)**, com o ESP32 simulado acessando a Internet de verdade. Como o Wokwi não tem o AD8232, o sensor foi modelado como um **chip personalizado** (pasta `simulacao_wokwi`) que gera um sinal de ECG sintético com BPM ajustável. O mesmo firmware pode ser gravado em uma placa física.

📹 **Vídeo de demonstração:** https://youtu.be/p9cjO6dPykU

![Simulação no Wokwi com o alerta ativado](docs/img/prints/fig14_alerta.png)

## 2. Estrutura do repositório

```
firmware/monitor_cardiaco_mqtt/monitor_cardiaco_mqtt.ino   código do ESP32 para a placa física (Arduino IDE)
simulacao_wokwi/                                            projeto do Wokwi: sketch, diagrama e chip AD8232 simulado
ferramentas/medir_latencia.py                               medição dos tempos de resposta via MQTT
docs/img/                                                   diagrama de montagem, fluxograma, arquitetura e sinal simulado
docs/img/prints/                                            capturas da simulação e do cliente MQTT
docs/resultados/                                            CSV e gráfico das medições
```

## 3. Hardware

| Componente | Qtd. | Função | Observação |
|---|---|---|---|
| ESP32-DevKitC (ESP-WROOM-32) | 1 | Microcontrolador com Wi-Fi integrado | Alimentado pelo USB (5 V); lógica de 3,3 V |
| Módulo AD8232 | 1 | Front-end analógico de ECG de uma derivação | Alimentação de 3,3 V; saída analógica |
| Eletrodos adesivos descartáveis + cabo P2 de 3 vias | 3 | Contato com a pele (RA, LA, RL) | Cabo vermelho = RA, amarelo = LA, verde = RL |
| LED vermelho 5 mm | 1 | Atuador visual | Em série com um resistor de 220 Ω |
| Buzzer ativo 3,3–5 V | 1 | Atuador sonoro | Ligado direto ao GPIO (corrente baixa) |
| Resistor 220 Ω | 1 | Limita a corrente do LED | |
| Protoboard de 830 pontos + jumpers | 1 | Montagem sem solda | |
| Cabo micro-USB | 1 | Alimentação e gravação | |

Não foram usadas peças impressas em 3D nem caixa; a montagem é feita na protoboard.

### Ligações

| AD8232 / atuador | ESP32 |
|---|---|
| 3.3V | 3V3 |
| GND | GND |
| OUTPUT | GPIO 34 (ADC1) |
| LO+ | GPIO 32 |
| LO- | GPIO 33 |
| SDN | não conectado |
| LED (ânodo, via 220 Ω) | GPIO 2 |
| Buzzer (+) | GPIO 25 |
| LED (cátodo) e buzzer (−) | GND |

![Diagrama de montagem](docs/img/diagrama_montagem.png)

## 4. Software

### Requisitos
- Arduino IDE 2.x com o pacote de placas **esp32** (Espressif)
- Bibliotecas: **PubSubClient** (Nick O'Leary) e **ArduinoJson** 7 (Benoit Blanchon)
- Para os testes: o [cliente MQTT web da HiveMQ](https://www.hivemq.com/demos/websocket-client/) (funciona no navegador) e Python 3 com `pip install paho-mqtt matplotlib`

### Como reproduzir no simulador (Wokwi)
Siga o passo a passo de [`simulacao_wokwi/LEIA-ME.md`](simulacao_wokwi/LEIA-ME.md): crie um projeto ESP32 no Wokwi, copie os arquivos da pasta e clique em ▶. Clique no chip AD8232 para mudar o BPM, simular eletrodo solto ou adicionar ruído.

### Como reproduzir com a placa física
1. Monte o circuito conforme a tabela acima.
2. Abra `firmware/monitor_cardiaco_mqtt/monitor_cardiaco_mqtt.ino` e preencha `WIFI_SSID` e `WIFI_SENHA`. Se quiser, troque `TOPICO_BASE` para não colidir com outros usuários do broker público.
3. Selecione a placa **ESP32 Dev Module**, escolha a porta e faça o upload.
4. Abra o Monitor Serial (115200 baud) para acompanhar a conexão e os valores publicados.
5. No cliente MQTT web da HiveMQ, conecte em `broker.hivemq.com` (porta 8884, WebSocket) e assine `mackenzie/victoria/cardio/#`. Para enviar comandos, publique em `mackenzie/victoria/cardio/cmd`.
6. Cole os eletrodos (RA: abaixo da clavícula direita, LA: abaixo da clavícula esquerda, RL: abaixo do abdome à direita) e fique parado.

### Como o código funciona
- **Aquisição:** `analogRead` no GPIO 34 a cada 4 ms (250 Hz). Se LO+ ou LO− estiver em nível alto, o eletrodo está solto e a amostra é descartada.
- **Detecção de batimentos:** o código acompanha o pico e o vale do sinal com médias móveis lentas e usa um limiar adaptativo em 60% da amplitude. Uma borda de subida acima do limiar, a mais de 300 ms do batimento anterior, é contada como um complexo QRS.
- **BPM:** `60000 / média dos últimos 5 intervalos R-R` (em ms).
- **Alerta:** se o BPM fica abaixo de 50 ou acima de 120, o alerta é ativado. No modo AUTO, o LED e o buzzer acompanham o alerta.
- **MQTT:** a biblioteca PubSubClient mantém a conexão TCP com o broker (keep-alive de 15 s e reconexão automática). Um *Last Will* publica `offline` se a placa cair.

## 5. Interfaces e protocolo MQTT

- Broker: `broker.hivemq.com:1883` (MQTT 3.1.1 sobre TCP, sem TLS; público e somente para testes)
- Prefixo dos tópicos: `mackenzie/victoria/cardio`

| Tópico | Direção | QoS / retain | Conteúdo |
|---|---|---|---|
| `…/bpm` | ESP32 → broker | 0 / não | `{"bpm":74,"eletrodo_solto":false,"alerta":false,"modo":"auto","t_deteccao":1763593200123,"t_envio":1763593200510}` |
| `…/alerta` | ESP32 → broker | 0 / sim | `"1"` (fora da faixa) ou `"0"` |
| `…/cmd` | cliente → ESP32 | 1 / não | `LED_ON`, `LED_OFF`, `BUZZER_ON`, `BUZZER_OFF`, `AUTO` ou `{"id":1,"acao":"LED_ON","t0":1763593200000}` |
| `…/ack` | ESP32 → broker | 0 / não | `{"id":1,"acao":"LED_ON","t0":…,"t_acao":…,"latencia_ms":38}` |
| `…/status` | ESP32 → broker | 1 / sim | `online` / `offline` (Last Will) |

Os horários são em milissegundos desde 01/01/1970 (UTC), obtidos por NTP no ESP32.

![Arquitetura de comunicação MQTT](docs/img/arquitetura_mqtt.png)

![Mensagens recebidas no cliente MQTT web](docs/img/prints/fig15_mqtt.png)

![Comando LED_ON e confirmação no /ack](docs/img/prints/fig18_comando.png)

### Interfaces físicas
- AD8232 → ESP32: sinal analógico de 0 a 3,3 V lido pelo ADC de 12 bits (0 a 4095); LO+ e LO− são sinais digitais.
- ESP32 → atuadores: saídas digitais de 3,3 V.
- ESP32 → Internet: Wi-Fi 802.11 b/g/n (2,4 GHz), TCP/IP, MQTT.

## 6. Medição dos tempos de resposta

```
cd ferramentas
python medir_latencia.py
```
O script envia 4 comandos para o LED e 4 para o buzzer e mede o tempo de ida e volta (RTT) até a confirmação em `…/ack`; o tempo comando → atuador é estimado como RTT/2. Depois, lê 4 mensagens de `…/bpm`; o tempo detecção → recebimento é a espera interna do ESP32 (`t_envio − t_deteccao`) somada a metade do RTT médio. Esse método não depende de sincronizar o relógio do ESP32 com o do computador, o que é essencial no Wokwi, onde a simulação roda mais devagar que o tempo real. Os resultados são gravados em `resultados_latencia.csv` e `grafico_latencia.png`.

Resultados obtidos (simulação no Wokwi, médias de 4 medições):

| Componente | Tempo médio |
|---|---|
| LED (comando → acionamento) | 274,6 ms |
| Buzzer (comando → acionamento) | 268,1 ms |
| AD8232 (detecção → recebimento no cliente MQTT) | 656,9 ms |

![Tempos de resposta](docs/resultados/grafico_latencia.png)

## 7. Fluxograma do firmware

![Fluxograma](docs/img/fluxograma.png)

## 8. Referências
- Analog Devices. *AD8232 Data Sheet*.
- Espressif. *ESP32 Series Datasheet* e *ESP32-DevKitC V4 User Guide*.
- OASIS. *MQTT Version 3.1.1*.
- PubSubClient: https://github.com/knolleary/pubsubclient
- ArduinoJson: https://arduinojson.org/
- HiveMQ – Public MQTT Broker: https://www.hivemq.com/mqtt/public-mqtt-broker/
- Wokwi – Chips API: https://docs.wokwi.com/chips-api/getting-started
