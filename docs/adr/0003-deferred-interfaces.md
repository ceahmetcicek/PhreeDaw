# 0003 — Ertelenen arayüz kararları: record-path PDC ve node removal

Durum: **Ertelendi** (bilinçli; M1'de arayüz büyütülmedi)

## Record-path PDC (stream 2 NEEDS_HUMAN #1)

`AudioNode.h` ve `AudioGraph`'de record portu yok. Kural 4 ("record
yolunda compansasyon") için kayıt yapan katman (M4/motor), giren kaydı
`AudioGraph::latencySamples()` kadar kendisi geciktirecek. Bu bir arayüz
kararı değil, kayıt yolu tasarım işi — kayıt özelliği gelene kadar
uygulanamaz. M4 ADR'si olarak yeniden açılacak.

## Node removal (stream 2 NEEDS_HUMAN #4)

Track silme UI'u gelene kadar `disconnect()`/`removeNode()` arayüze
eklenmeyecek. Havuz 256 düğüm ile sınırlı; M1'de 4 track + master = 5 düğüm.
Arayüz büyümesi geldiğinde: connect-time rebuild serbest bırakılan slotu
yeniden boyutlandırmalı; ayrı bir ADR ile.

## Yapısal değişiklik serileştirme (stream 2 NEEDS_HUMAN #3)

`addNode`/`connect`/`prepare` process() ile eşzamanlı çalışmaz. M1 offline
render tek iş parçacıklı; gerçek callback'e geçince değişiklikler ses
kuyruğu üzerinden iletilecek (kural 2). M1'de ek mekanizma yok —
`MixerSession` arayüzü buna izin verecek şekilde dar tutuldu
(değişiklikler yalnızca process çağrıları arasında).
