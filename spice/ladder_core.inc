* The ladder filter by itself: the board's filter (ladder_filter.inc) and, in place of the amplifier that
* follows it, that amplifier's input network with its bias node standing in as ground.
.include ladder_filter.inc
R2  out c6 82k
C6  c6 vca 0.33u
R34 vca 0 820
