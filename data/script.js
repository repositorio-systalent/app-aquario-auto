let pausarPolling = false;
let ultimaDistAq = null;
let cfgAqMaxMm = 140;

function trocarTela(id) {
  document.getElementById('tela-dashboard').classList.add('hidden');
  document.getElementById('tela-config').classList.add('hidden');
  document.getElementById('tela-logs').classList.add('hidden');
  document.getElementById('tela-sistema').classList.add('hidden');
  document.getElementById('tela-' + id).classList.remove('hidden');

  document.querySelectorAll('nav button').forEach(btn => btn.classList.remove('active'));
  const navBtn = document.getElementById('nav-' + id);
  if (navBtn) navBtn.classList.add('active');

  if (id === 'config' || id === 'sistema') {
    carregarConfiguracoes();
  } else if (id === 'logs') {
    carregarLogs();
  }
}

document.getElementById('rad_1x').addEventListener('change', () => {
  document.getElementById('box_hora2').style.display = 'none';
});
document.getElementById('rad_2x').addEventListener('change', () => {
  document.getElementById('box_hora2').style.display = 'block';
});

let drenoLigado = false, timerDrenoInterval = null, segDreno = 0;
let encheLigado = false, timerEncheInterval = null, segEnche = 0;

function toggleBomba(tipo) {
  if (tipo === 'dreno') {
    drenoLigado = !drenoLigado;
    fetch('/api/bomba?tipo=dreno&acao=' + (drenoLigado ? 'liga' : 'desliga'));
    if (drenoLigado) {
      segDreno = 0;
      timerDrenoInterval = setInterval(() => {
        segDreno++;
        document.getElementById('timer_dreno').innerText = segDreno;
      }, 1000);
    } else {
      clearInterval(timerDrenoInterval);
    }
  } else {
    if (!encheLigado) {
      const limiteCriticoMm = Math.max(0, cfgAqMaxMm - 10);
      if (ultimaDistAq !== null && ultimaDistAq > 0 && ultimaDistAq < 2000 && ultimaDistAq <= limiteCriticoMm) {
        alert(
          '⚠️ ALERTA DE SEGURANÇA: Não é seguro ligar a bomba de enchimento!\n\n' +
          'O nível atual da água (' + ultimaDistAq + ' mm) está 1 cm ou mais acima do nível máximo do aquário (' + cfgAqMaxMm + ' mm).'
        );
        return;
      }

      fetch('/api/bomba?tipo=enche&acao=liga')
        .then(async r => {
          const res = await r.json();
          if (!r.ok || res.status === 'erro') {
            alert('⚠️ ' + (res.mensagem || 'Bloqueado por segurança de nível!'));
            return;
          }
          encheLigado = true;
          segEnche = 0;
          timerEncheInterval = setInterval(() => {
            segEnche++;
            document.getElementById('timer_enche').innerText = segEnche;
          }, 1000);
        })
        .catch(() => {
          alert('Erro de comunicação com o ESP32 ao tentar acionar a bomba de enchimento.');
        });
    } else {
      encheLigado = false;
      fetch('/api/bomba?tipo=enche&acao=desliga');
      clearInterval(timerEncheInterval);
    }
  }
}

function resetBoots() {
  fetch('/api/reset_boot', { method: 'POST' }).then(() => atualizarDashboard());
}

function carregarConfiguracoes() {
  fetch('/api/config')
    .then(r => r.json())
    .then(cfg => {
      if (cfg.tpa_periodicidade === 2) {
        document.getElementById('rad_2x').checked = true;
        document.getElementById('box_hora2').style.display = 'block';
      } else {
        document.getElementById('rad_1x').checked = true;
        document.getElementById('box_hora2').style.display = 'none';
      }

      cfgAqMaxMm = cfg.aq_dist_max_mm;

      document.getElementById('cfg_hora1').value = cfg.tpa_hora1;
      document.getElementById('cfg_hora2').value = cfg.tpa_hora2;
      document.getElementById('cfg_aq_max').value = cfg.aq_dist_max_mm;
      document.getElementById('cfg_aq_min').value = cfg.aq_dist_min_mm;
      document.getElementById('cfg_res_max').value = cfg.res_dist_max_mm;
      document.getElementById('cfg_res_min').value = cfg.res_dist_min_mm;
      document.getElementById('cfg_res_vol').value = cfg.res_volume_total_l;
      document.getElementById('cfg_res_critico').value = cfg.res_percent_critico;
      document.getElementById('cfg_tempo_dreno').value = cfg.tempo_max_drenagem_seg;
      document.getElementById('cfg_tempo_enche').value = cfg.tempo_max_enchimento_seg;
      document.getElementById('wifi_ssid').value = cfg.wifi_ssid;
      document.getElementById('wifi_pass').value = "";
      document.getElementById('cfg_pausa_dreno').value = cfg.tempo_pausa_pos_dreno_seg;
      document.getElementById('cfg_estab_seg').value = cfg.tempo_estabilizacao_seg;
      document.getElementById('cfg_estab_tol').value = cfg.tolerancia_estabilizacao_mm;

      document.getElementById('cfg_temp_ativo').checked = cfg.temp_controle_ativo;
      document.getElementById('cfg_temp_min_liga').value = cfg.temp_min_liga;
      document.getElementById('cfg_temp_min_desliga').value = cfg.temp_min_desliga;
      document.getElementById('cfg_temp_max_liga').value = cfg.temp_max_liga;
      document.getElementById('cfg_temp_max_desliga').value = cfg.temp_max_desliga;

      const elNivelAtivo = document.getElementById('cfg_nivel_ativo');
      if (elNivelAtivo) {
        elNivelAtivo.checked = cfg.nivel_auto_ativo;
        document.getElementById('cfg_nivel_hora').value = cfg.nivel_hora_validacao || '15:00';
        document.getElementById('cfg_nivel_tol_mm').value = cfg.nivel_min_toleravel_mm || 10;
      }
      const refAqMax = document.getElementById('ref_aq_max_nivel');
      if (refAqMax) refAqMax.innerText = cfg.aq_dist_max_mm;

      const elDevId = document.getElementById('sys_device_id');
      if (elDevId) {
        elDevId.value = cfg.device_id || '';
        document.getElementById('sys_device_nome').value = cfg.device_nome || '';
        document.getElementById('sys_servidor_ativo').checked = Boolean(cfg.servidor_ativo);
        document.getElementById('sys_servidor_url').value = cfg.servidor_url || '';
      }
    });
}

function salvarConfigTPA() {
  pausarPolling = true;
  mostrarLoading('Salvando configurações da TPA no Cartão SD...');

  const periodicidade = document.getElementById('rad_2x').checked ? 2 : 1;
  const dados = {
    tpa_periodicidade: periodicidade,
    tpa_hora1: document.getElementById('cfg_hora1').value,
    tpa_hora2: document.getElementById('cfg_hora2').value,
    aq_dist_max_mm: parseInt(document.getElementById('cfg_aq_max').value),
    aq_dist_min_mm: parseInt(document.getElementById('cfg_aq_min').value),
    res_dist_max_mm: parseInt(document.getElementById('cfg_res_max').value),
    res_dist_min_mm: parseInt(document.getElementById('cfg_res_min').value),
    res_volume_total_l: parseFloat(document.getElementById('cfg_res_vol').value),
    res_percent_critico: parseFloat(document.getElementById('cfg_res_critico').value),
    tempo_max_drenagem_seg: parseInt(document.getElementById('cfg_tempo_dreno').value),
    tempo_max_enchimento_seg: parseInt(document.getElementById('cfg_tempo_enche').value),
    tempo_pausa_pos_dreno_seg: parseInt(document.getElementById('cfg_pausa_dreno').value),
    tempo_estabilizacao_seg: parseInt(document.getElementById('cfg_estab_seg').value),
    tolerancia_estabilizacao_mm: parseInt(document.getElementById('cfg_estab_tol').value)
  };

  fetch('/api/config_tpa', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(dados)
  })
    .then(async r => {
      const res = await r.json();
      esconderLoading();
      if (!r.ok || res.status === 'erro') {
        alert('❌ Erro: ' + (res.mensagem || 'Falha ao salvar no Cartão SD'));
      } else {
        alert('✅ ' + (res.mensagem || 'Configurações de TPA salvas e aplicadas!'));
        carregarConfiguracoes();
      }
    })
    .catch(() => {
      esconderLoading();
      alert('Falha de comunicação com o ESP32 ao salvar TPA.');
    })
    .finally(() => {
      pausarPolling = false;
    });
}

function salvarConfigNivel() {
  const tolMm = parseInt(document.getElementById('cfg_nivel_tol_mm').value);
  const horaVal = document.getElementById('cfg_nivel_hora').value;

  if (!horaVal) {
    alert('Informe um horário válido para a verificação diária do nível.');
    return;
  }
  if (isNaN(tolMm) || tolMm < 2 || tolMm > 100) {
    alert('A queda máxima tolerável deve estar entre 2 mm e 100 mm.');
    return;
  }

  pausarPolling = true;
  mostrarLoading('Salvando ajustes do nível no Cartão SD...');

  const dadosNivel = {
    nivel_auto_ativo: document.getElementById('cfg_nivel_ativo').checked,
    nivel_hora_validacao: horaVal,
    nivel_min_toleravel_mm: tolMm
  };

  fetch('/api/config_nivel', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(dadosNivel)
  })
    .then(async r => {
      const res = await r.json();
      esconderLoading();
      if (!r.ok || res.status === 'erro') {
        alert('❌ Erro: ' + (res.mensagem || 'Falha ao salvar no Cartão SD'));
      } else {
        alert('✅ ' + (res.mensagem || 'Ajustes do nível da água salvos com sucesso!'));
        carregarConfiguracoes();
      }
    })
    .catch(() => {
      esconderLoading();
      alert('Erro ao salvar ajustes do nível da água.');
    })
    .finally(() => {
      pausarPolling = false;
    });
}

function salvarConfigWiFi() {
  mostrarLoading('Gravando Wi-Fi no Cartão SD...');

  const dados = {
    wifi_ssid: document.getElementById('wifi_ssid').value,
    wifi_pass: document.getElementById('wifi_pass').value
  };

  fetch('/api/config_wifi', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(dados)
  })
    .then(async r => {
      const res = await r.json();
      if (!r.ok || res.status === 'erro') {
        esconderLoading();
        alert('❌ Erro: ' + (res.mensagem || 'Falha ao salvar Wi-Fi no SD'));
        return;
      }
      mostrarLoading('Configurações salvas! Reiniciando ESP32 e recarregando página...');
      setTimeout(() => { location.reload(); }, 5000);
    }).catch(() => {
      esconderLoading();
      alert('Erro de comunicação ao salvar Wi-Fi.');
    });
}

function abrirModalWifi() {
  document.getElementById('modal-wifi').classList.remove('hidden');
  document.getElementById('scan-status').innerText = 'Buscando redes próximas...';
  const lista = document.getElementById('lista-redes');
  lista.innerHTML = '';

  fetch('/api/wifi_scan')
    .then(r => r.json())
    .then(redes => {
      document.getElementById('scan-status').innerText = 'Selecione uma rede abaixo:';
      redes.forEach(rede => {
        const li = document.createElement('li');
        li.innerHTML = `<strong>${rede.ssid}</strong> <span>${rede.rssi} dBm</span>`;
        li.onclick = () => {
          document.getElementById('wifi_ssid').value = rede.ssid;
          fecharModalWifi();
        };
        lista.appendChild(li);
      });
    });
}

function fecharModalWifi() {
  document.getElementById('modal-wifi').classList.add('hidden');
}

function atualizarDashboard() {
  if (pausarPolling) {
    setTimeout(atualizarDashboard, 2500);
    return;
  }

  fetch('/api/status')
    .then(r => r.json())
    .then(data => {
      ultimaDistAq = data.dist_aquario;

      document.getElementById('temp').innerText = data.temperatura.toFixed(1);

      const stTermico = document.getElementById('status_termico');
      if (stTermico) {
        if (data.aquecedor_ligado) {
          stTermico.innerText = '🔥 Aquecedor LIGADO';
        } else if (data.cooler_ligado) {
          stTermico.innerText = '❄️ Cooler LIGADO';
        } else {
          stTermico.innerText = '✅ Estável (Desligado)';
        }
      }

      document.getElementById('data_hora').innerText = data.data_hora;
      document.getElementById('vol_aq').innerText = data.volume_aquario.toFixed(2);
      document.getElementById('dist_aq').innerText = data.dist_aquario;
      document.getElementById('vol_res').innerText = data.volume_reservatorio.toFixed(2);
      document.getElementById('perc_res').innerText = data.percent_reservatorio.toFixed(0);
      document.getElementById('dist_res').innerText = data.dist_reservatorio;
      document.getElementById('ult_tpa').innerText = data.ultima_tpa || 'Nenhuma';
      document.getElementById('vol_ult_tpa').innerText = data.vol_ultima_tpa.toFixed(2);
      document.getElementById('prox_tpa').innerText = data.proxima_tpa;
      document.getElementById('boots').innerText = data.boot_counter;

      const cardTpaAtiva = document.getElementById('card-tpa-ativa');
      const btnExecutarTpa = document.getElementById('btn-executar-tpa');
      if (cardTpaAtiva) {
        if (data.tpa_em_andamento) {
          document.getElementById('tpa_estado').innerText = data.tpa_estado;
          cardTpaAtiva.classList.remove('hidden');
          if (btnExecutarTpa) btnExecutarTpa.classList.add('hidden');
        } else {
          cardTpaAtiva.classList.add('hidden');
          if (btnExecutarTpa) btnExecutarTpa.classList.remove('hidden');
        }
      }

      const alerta = document.getElementById('alerta_critico');
      if (data.nivel_critico || data.reservatorio_vazio) {
        alerta.classList.remove('hidden');
      } else {
        alerta.classList.add('hidden');
      }

      const liveAq = document.getElementById('live_dist_aq');
      const liveAqNivel = document.getElementById('live_dist_aq_nivel');
      const liveRes = document.getElementById('live_dist_res');
      const liveTemp = document.getElementById('live_temp_cfg');
      if (liveAq) liveAq.innerText = data.dist_aquario;
      if (liveAqNivel) liveAqNivel.innerText = data.dist_aquario;
      if (liveRes) liveRes.innerText = data.dist_reservatorio;
      if (liveTemp) liveTemp.innerText = data.temperatura.toFixed(1);
    })
    .finally(() => {
      setTimeout(atualizarDashboard, 2500);
    });
}

function carregarLogs() {
  document.getElementById('box-log-tpa').innerText = 'Buscando históricos de execução...';
  document.getElementById('box-log-erro').innerText = 'Buscando erros...';

  fetch('/api/logs')
    .then(r => r.json())
    .then(data => {
      document.getElementById('box-log-tpa').innerText = data.tpa_log;
      document.getElementById('box-log-erro').innerText = data.err_log;
    });
}

function limparLog(tipo) {
  if (!confirm('Deseja realmente apagar este arquivo de log?')) return;
  fetch('/api/logs/clear?tipo=' + tipo, { method: 'POST' })
    .then(() => carregarLogs());
}

function mostrarLoading(texto) {
  document.getElementById('loading-text').innerText = texto || 'Processando...';
  document.getElementById('loading-overlay').classList.remove('hidden');
}

function esconderLoading() {
  document.getElementById('loading-overlay').classList.add('hidden');
}

function interromperTPA() {
  if (!confirm('Deseja interromper imediatamente a operação em andamento e desligar as bombas?')) return;

  pausarPolling = true;
  fetch('/api/tpa/abort', { method: 'POST' })
    .then(r => r.json())
    .then(() => {
      alert('Operação interrompida! As bombas foram desligadas.');
    })
    .finally(() => {
      pausarPolling = false;
      atualizarDashboard();
    });
}

function executarTPAAgora() {
  if (!confirm('Deseja iniciar uma TPA completa agora? (O agendamento automático será mantido)')) return;

  pausarPolling = true;
  fetch('/api/tpa/start', { method: 'POST' })
    .then(r => r.json())
    .then(res => {
      if (res.status === 'erro') {
        alert(res.mensagem);
      }
    })
    .finally(() => {
      pausarPolling = false;
      atualizarDashboard();
    });
}

function salvarConfigTemp() {
  const minLiga = parseFloat(document.getElementById('cfg_temp_min_liga').value);
  const minDesliga = parseFloat(document.getElementById('cfg_temp_min_desliga').value);
  const maxLiga = parseFloat(document.getElementById('cfg_temp_max_liga').value);
  const maxDesliga = parseFloat(document.getElementById('cfg_temp_max_desliga').value);

  if (minLiga >= minDesliga) {
    alert('A temperatura para ligar o aquecedor deve ser menor que a de desligar.');
    return;
  }
  if (maxLiga <= maxDesliga) {
    alert('A temperatura para ligar o cooler deve ser maior que a de desligar.');
    return;
  }
  if (minDesliga >= maxDesliga) {
    alert('A faixa do aquecedor e do cooler não pode se cruzar (mantenha uma zona morta entre eles).');
    return;
  }

  pausarPolling = true;
  mostrarLoading('Salvando configurações de temperatura no Cartão SD...');

  const dadosTemp = {
    temp_controle_ativo: document.getElementById('cfg_temp_ativo').checked,
    temp_min_liga: minLiga,
    temp_min_desliga: minDesliga,
    temp_max_liga: maxLiga,
    temp_max_desliga: maxDesliga
  };

  fetch('/api/config_temp', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(dadosTemp)
  })
    .then(async r => {
      const res = await r.json();
      esconderLoading();
      if (!r.ok || res.status === 'erro') {
        alert('❌ Erro: ' + (res.mensagem || 'Falha ao salvar no Cartão SD'));
      } else {
        alert('✅ ' + (res.mensagem || 'Configurações de temperatura salvas e aplicadas!'));
        carregarConfiguracoes();
      }
    })
    .catch(() => {
      esconderLoading();
      alert('Erro ao salvar configurações de temperatura.');
    })
    .finally(() => {
      pausarPolling = false;
    });
}

function salvarConfigServidor() {
  const url = document.getElementById('sys_servidor_url').value.trim();
  const ativo = document.getElementById('sys_servidor_ativo').checked;

  if (ativo && !url.startsWith('http://') && !url.startsWith('https://')) {
    alert('Informe uma URL válida começando com http:// (ex: http://192.168.15.20:5000).');
    return;
  }

  mostrarLoading('Salvando integração com servidor no Cartão SD...');
  fetch('/api/config_servidor', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({
      device_nome: document.getElementById('sys_device_nome').value.trim(),
      servidor_ativo: ativo,
      servidor_url: url
    })
  })
    .then(async r => {
      const res = await r.json();
      esconderLoading();
      if (!r.ok || res.status === 'erro') {
        alert('❌ Erro: ' + (res.mensagem || 'Falha ao salvar no SD'));
      } else {
        alert('✅ ' + (res.mensagem || 'Configuração do servidor salva com sucesso!'));
        carregarConfiguracoes();
      }
    })
    .catch(() => {
      esconderLoading();
      alert('Erro ao salvar configuração do servidor.');
    });
}

function recuperarBackupServidor() {
  if (!confirm('Deseja recuperar o backup de configurações do servidor, sobrescrever o Cartão SD e reiniciar o ESP32?')) return;

  pausarPolling = true;
  const msgEl = document.getElementById('msg_backup_servidor');
  if (msgEl) {
    msgEl.style.color = '#38bdf8';
    msgEl.innerText = 'Buscando backup no servidor...';
  }
  mostrarLoading('Recuperando backup do servidor e gravando no Cartão SD...');

  fetch('/api/config_recuperar_servidor', { method: 'POST' })
    .then(async r => {
      const res = await r.json();
      if (!r.ok || res.status === 'erro') {
        esconderLoading();
        const errTxt = res.mensagem || 'Falha ao recuperar backup do servidor.';
        if (msgEl) {
          msgEl.style.color = '#ef4444';
          msgEl.innerText = '❌ ' + errTxt;
        }
        alert('❌ ' + errTxt);
        pausarPolling = false;
        return;
      }

      if (msgEl) {
        msgEl.style.color = '#10b981';
        msgEl.innerText = '✅ ' + res.mensagem;
      }
      mostrarLoading('Backup gravado no SD! Reiniciando ESP32 e recarregando...');
      setTimeout(() => { location.reload(); }, 5000);
    })
    .catch(() => {
      esconderLoading();
      const errTxt = 'Erro de comunicação com o ESP32 ao tentar recuperar backup.';
      if (msgEl) {
        msgEl.style.color = '#ef4444';
        msgEl.innerText = '❌ ' + errTxt;
      }
      alert('❌ ' + errTxt);
      pausarPolling = false;
    });
}

function reconfigurarSensoresI2C() {
  pausarPolling = true;
  mostrarLoading('Reiniciando barramento I2C e reendereçando sensores...');
  fetch('/api/sensores/reconfigurar', { method: 'POST' })
    .then(r => r.json())
    .then(res => {
      esconderLoading();
      alert(res.mensagem || 'Sensores I2C reconfigurados!');
      atualizarDashboard();
    })
    .catch(() => {
      esconderLoading();
      alert('Erro ao comunicar com o ESP32 para reconfigurar sensores.');
    })
    .finally(() => {
      pausarPolling = false;
    });
}

window.onload = atualizarDashboard;
