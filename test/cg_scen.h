/* CPU v CPU games, hashed after every shot (PC and Z80 must agree) */
static game_t G; static table_t T; static cpu_t C; static cpu_shot_t S;
static uint32_t th(void){ uint32_t h=0; for(uint8_t i=0;i<NUM_BALLS;i++){ h=h*31+(uint32_t)T.balls[i].x; h=h*31+(uint32_t)T.balls[i].y; h=h*31+T.balls[i].state; }
  h=h*31+(uint32_t)game_phase(&G); h=h*31+(uint32_t)game_current(&G); h=h*31+(uint32_t)game_winner(&G); h=h*31+G.last_foul; return h; }
/* plays up to maxs shots; out[k] = hash after shot k; returns shots (or negative error) */
static int16_t cg_play(uint8_t mode, uint8_t level, uint8_t players, uint32_t seed, uint16_t maxs, uint32_t *out){
  game_config_t c; game_config_default(&c, mode); c.cpu_mask=0xFF; c.cpu_level=level; if(players) c.players=players;
  table_clear(&T); game_init(&G,&c); game_new_frame(&G,&T,0);
  uint16_t shots=0;
  while(game_phase(&G)!=PHASE_FRAME_OVER){
    if(shots>=maxs) break;
    if(game_phase(&G)==PHASE_PLACE_CUE){ fx x,y; game_cpu_place(&G,&T,&x,&y); if(!game_place_cue(&G,&T,x,y)){ game_default_cue_pos(&G,&T,&x,&y); if(!game_place_cue(&G,&T,x,y)) return -2; } }
    if(game_deciding(&G)) game_decide(&G, game_cpu_play_on(&G,&T));
    if(game_choosing(&G)){ game_choose(&G,&T,game_cpu_choice(&G,&T)); continue; }
    game_cpu_begin(&G,&C,&T,seed+(uint32_t)shots*77u);
    while(!cpu_think(&C,&G.eng,&T)) {}
    cpu_get_shot(&C,&S);
    if(game_needs_call(&G)) game_set_call_pocket(&G, cpu_target_pocket(&C));
    if(!game_take_shot(&G,&T,S.dx,S.dy,S.power,S.side,S.top,cpu_target(&C),S.push && game_push_available(&G))) return -3;
    if(S.elev) table_shot_curl(&T,(fx)S.elev*(FX_ONE/4));
    while(!game_update(&G,&T)) {}
    out[shots++]=th();
  }
  return (int16_t)shots;
}
