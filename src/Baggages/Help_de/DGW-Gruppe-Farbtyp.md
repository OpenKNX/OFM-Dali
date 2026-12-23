### Farbtyp in Gruppen

Alle EVGs einer Gruppe sollten denselben Farbtyp haben wie die Gruppe (z. B. alle RGBW).

Ein Farbbefehl an die Gruppe geht per DALI an alle EVGs der Gruppe. Das Gateway führt danach die gespeicherte Farbe und den Farbstatus der einzelnen EVGs nach, aber nur bei EVGs mit demselben Farbtyp wie die Gruppe. Es wird nicht umgerechnet.

Bei EVGs mit anderem Farbtyp bleiben die gespeicherte Farbe und der Farbstatus auf dem alten Wert. Wird ein solches EVG später einzeln eingeschaltet, kommt es in seiner eigenen, zuletzt gespeicherten Farbe.

Das Gateway meldet solche EVGs beim Start im Log.
