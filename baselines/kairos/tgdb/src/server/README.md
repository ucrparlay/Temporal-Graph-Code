TODO: Add some basic description about this gRPC service.

## Prometheus monitoring dashboard

Steps below were tested on Ubuntu 18.04, using the SystemD service version of Prometheus.

### Installation
```bash
sudo apt install prometheus prometheus-node-exporter
```

### Enabling and starting the service

Start up the service:
```bash
sudo systemctl start prometheus
sudo systemctl enable prometheus
```

Check its status to make sure the install is ok (should say **active**):
```
sudo systemctl status prometheus

● prometheus.service - Monitoring system and time series database
   Loaded: loaded (/lib/systemd/system/prometheus.service; enabled; vendor preset: enable
   Active: active (running) since Thu 2020-05-21 16:44:33 EDT; 1min 4s ago
     Docs: https://prometheus.io/docs/introduction/overview/
 Main PID: 4077 (prometheus)
    Tasks: 14 (limit: 4915)
   CGroup: /system.slice/prometheus.service
           └─4077 /usr/bin/prometheus
```

### Updating it to scrape TGDB service metrics

Stop the service:
```bash
sudo systemctl stop prometheus
```

Replace its default config file with the one included in the TGDB gRPC service directory:
```bash
sudo cp tgdb/src/server/prometheus.yml /etc/prometheus/
```

Restart the service:
```bash
sudo systemctl start prometheus
```

Once service is active (see instructions above), open browser at prometheus server, e.g.,:
```bash
firefox http://localhost:9090
```

In the main screen (graph dashboard) you can search for metrics starting with `tgdb` (specific to the TGDB service), or `node` (machine information scraped via [Prometheus's node exporter](https://github.com/prometheus/node_exporter)).  If node-exporter metrics are not being displayed, may need to manually enable and start the node-exporter service:
```bash
sudo systemctl start prometheus-node-exporter
sudo systemctl enable prometheus-node-exporter
```

### Stopping all Prometheus-related services

```bash
sudo systemctl stop prometheus-node-exporter
sudo systemctl stop prometheus
```
