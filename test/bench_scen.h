/* shared scenario: break shot then N follow-up shots; returns hash after each shot */
static uint32_t hash_table(const table_t *t){ uint32_t h=0; for(int i=0;i<NUM_BALLS;i++){ const ball_t*b=&t->balls[i]; h=h*31+(uint32_t)b->x; h=h*31+(uint32_t)b->y; h=h*31+b->state;} return h; }
