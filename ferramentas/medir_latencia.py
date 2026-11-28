"""
Medição dos tempos de resposta do protótipo via MQTT.

  1) Atuadores: envia 4 comandos para o LED e 4 para o buzzer e mede o tempo
     entre o envio do comando (t0) e o acionamento do pino no ESP32 (t_acao,
     informado na mensagem de confirmação em <base>/ack). Também mede o tempo
     de ida e volta (RTT) pelo relógio do próprio computador.
  2) Sensor: recebe 4 mensagens de <base>/bpm e mede o tempo entre a detecção
     do batimento no ESP32 (t_deteccao) e a chegada da mensagem aqui.

Os resultados são gravados em resultados_latencia.csv e o gráfico em
grafico_latencia.png (para inserir no artigo).

Requisitos:  pip install paho-mqtt matplotlib
Importante:  sincronize o relógio do computador (Windows: Configurações > Hora >
             "Sincronizar agora"). O ESP32 usa NTP; a diferença entre os relógios
             entra no erro da medição (o RTT/2 serve de conferência).
Uso:         python medir_latencia.py
"""
import csv
import json
import threading
import time

import paho.mqtt.client as mqtt

BROKER = "broker.hivemq.com"
PORTA = 1883
BASE = "mackenzie/victoria/cardio"
N_MEDIDAS = 4

acks = {}
evento_ack = threading.Event()
leituras_bpm = []


def agora_ms():
    return int(time.time() * 1000)


def ao_conectar(cliente, userdata, flags, rc, properties=None):
    cliente.subscribe(f"{BASE}/ack", qos=1)
    cliente.subscribe(f"{BASE}/bpm", qos=0)


def ao_receber(cliente, userdata, msg):
    t_rec = agora_ms()
    try:
        dados = json.loads(msg.payload.decode())
    except ValueError:
        return
    if msg.topic.endswith("/ack"):
        acks[dados.get("id")] = (dados, t_rec)
        evento_ack.set()
    elif msg.topic.endswith("/bpm"):
        leituras_bpm.append((dados, t_rec))


def main():
    try:
        cliente = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"medidor-{agora_ms()}")
    except AttributeError:  # paho-mqtt 1.x
        cliente = mqtt.Client(client_id=f"medidor-{agora_ms()}")
    cliente.on_connect = ao_conectar
    cliente.on_message = ao_receber
    cliente.connect(BROKER, PORTA, 30)
    cliente.loop_start()
    time.sleep(2)

    linhas = []
    id_cmd = 1

    for atuador in ("LED", "BUZZER"):
        for n in range(1, N_MEDIDAS + 1):
            for acao in (f"{atuador}_ON", f"{atuador}_OFF"):
                evento_ack.clear()
                t0 = agora_ms()
                cliente.publish(f"{BASE}/cmd", json.dumps({"id": id_cmd, "acao": acao, "t0": t0}), qos=1)
                if not evento_ack.wait(5):
                    print(f"Sem resposta para {acao} (id {id_cmd})")
                elif acao.endswith("_ON"):
                    dados, t_rec = acks[id_cmd]
                    lat = dados["t_acao"] - t0
                    rtt = t_rec - t0
                    linhas.append([n, atuador, "comando -> acionamento", lat, rtt])
                    print(f"{atuador} medida {n}: {lat} ms (RTT {rtt} ms)")
                id_cmd += 1
                time.sleep(1)
    cliente.publish(f"{BASE}/cmd", "AUTO", qos=1)

    print("Aguardando leituras do sensor (mantenha os eletrodos conectados)...")
    leituras_bpm.clear()
    while len(leituras_bpm) < N_MEDIDAS + 1:
        time.sleep(0.2)
    for n, (dados, t_rec) in enumerate(leituras_bpm[1:N_MEDIDAS + 1], start=1):
        lat_det = t_rec - dados["t_deteccao"]
        lat_rede = t_rec - dados["t_envio"]
        linhas.append([n, "AD8232", "deteccao -> recebimento", lat_det, lat_rede])
        print(f"AD8232 medida {n}: {lat_det} ms (somente rede: {lat_rede} ms), BPM={dados['bpm']}")

    cliente.loop_stop()

    # Estimativa que NÃO depende do relógio do ESP32 (no Wokwi, o relógio simulado
    # atrasa em relação ao real porque a simulação roda mais devagar):
    #   atuador = RTT / 2 (ida e volta medida só no relógio do computador)
    #   sensor  = espera interna até a publicação (t_envio - t_deteccao, mesmo relógio)
    #             + metade do RTT médio (trajeto ESP32 -> broker -> cliente)
    rtts = [l[4] for l in linhas if l[1] in ("LED", "BUZZER")]
    meio_rtt = sum(rtts) / len(rtts) / 2 if rtts else 0
    for l in linhas:
        if l[1] in ("LED", "BUZZER"):
            l.append(l[4] / 2)
        else:
            espera = l[3] - l[4]   # (t_rec - t_det) - (t_rec - t_envio) = t_envio - t_det
            l.append(espera + meio_rtt)
    with open("resultados_latencia.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f, delimiter=";")
        w.writerow(["medida", "componente", "tipo", "tempo_relogios_ms", "rtt_ou_rede_ms", "tempo_estimado_ms"])
        w.writerows([[*l[:5], round(l[5], 1)] for l in linhas])

    print("\nMédias (tempo estimado, independente do relógio do ESP32):")
    medias = {}
    for comp in ("LED", "BUZZER", "AD8232"):
        vals = [l[5] for l in linhas if l[1] == comp]
        if vals:
            medias[comp] = sum(vals) / len(vals)
            print(f"  {comp}: {medias[comp]:.1f} ms  -> medidas: {[round(v, 1) for v in vals]}")

    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(figsize=(7, 4))
    for comp, marcador in (("LED", "o"), ("BUZZER", "s"), ("AD8232", "^")):
        xs = [l[0] for l in linhas if l[1] == comp]
        ys = [l[5] for l in linhas if l[1] == comp]
        if xs:
            ax.plot(xs, ys, marker=marcador, label=f"{comp} (média {medias[comp]:.0f} ms)")
    ax.set_xlabel("Número da medida")
    ax.set_ylabel("Tempo de resposta (ms)")
    ax.set_xticks(range(1, N_MEDIDAS + 1))
    ax.grid(alpha=0.3)
    ax.legend(loc="upper left")
    fig.tight_layout()
    fig.savefig("grafico_latencia.png", dpi=200)
    print("Arquivos gerados: resultados_latencia.csv e grafico_latencia.png")


if __name__ == "__main__":
    main()
