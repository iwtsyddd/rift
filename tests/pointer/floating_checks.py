"""Only inputs/captures on the disposable parent created by smoke.py."""

def check_floating(ctx,chord,key,modifier):
    wait,feed,fixture,marker,move,click=(ctx[k] for k in ('wait','feed','fixture','marker','move','click'))
    x,y=ctx['wrapper']()['at']; w,h=ctx['wrapper']()['size']
    def log(n): return ctx['read'](n+'.out')
    red=(208,44,55); green=(40,180,120)
    def box(tag='float-current',color=green):
        return ctx['tile_bbox'](ctx['snap'](tag),color)
    def dimensions(r): return r[2]-r[0],r[3]-r[1]
    move(1,1)
    a=fixture('float-a','ffd02c37');marker('float-a','COMMIT root')
    b=fixture('float-b','ff28b478');marker('float-b','COMMIT root')
    wait(lambda: box()==(x+w//2+5,y+32,x+w-4,y+h-4))
    chord(47) # Mod+V
    expected=(w*2//3,(h-28)*2//3)
    initial=wait(lambda: r if (r:=box('float-centered')) and dimensions(r)==expected else None)
    assert abs(initial[0]+initial[2]-(2*x+w))<=1 and abs(initial[1]+initial[3]-(2*y+28+h))<=1
    assert box('float-tile-under',red)==(x+4,y+32,x+w-4,y+h-4)
    def gesture(button,dx,dy):
        sx,sy=initial[0]+30,initial[1]+30
        move(sx,sy); modifier(True); click(1,button); move(sx+dx,sy+dy); click(0,button); modifier(False)
    start=len(log('float-b')); cfg=len(log('float-a'))
    gesture(272,25,18)
    moved=tuple(v+(25 if i%2==0 else 18) for i,v in enumerate(initial))
    wait(lambda: box('float-moved')==moved)
    gesture(273,-37,-21)
    resized=(moved[0],moved[1],moved[2]-37,moved[3]-21)
    wait(lambda: box('float-resized')==resized)
    assert 'BTN ' not in log('float-b')[start:]
    assert 'TOP ' not in log('float-a')[cfg:]  # no tile reflow during either gesture
    assert f'COMMIT root {resized[2]-resized[0]}x{resized[3]-resized[1]}' in log('float-b')[start:]
    move(resized[0]+35,resized[1]+40); click(1);click(0);key(45)
    marker('float-b','BTN 272 0'); marker('float-b','KEY 45 0')
    move(1,1)
    chord(50);wait(lambda: 'max=1 full=0 active=1' in log('float-b'))
    chord(50);wait(lambda: box('float-restore-max')==resized)
    chord(33);wait(lambda: 'full=1 active=1' in log('float-b'))
    chord(33);wait(lambda: box('float-restore-full')==resized)
    chord(3);wait(lambda: box('float-hidden') is None)
    chord(2);wait(lambda: box('float-restored-workspace')==resized)
    chord(47);wait(lambda: box()==(x+w//2+5,y+32,x+w-4,y+h-4))
    chord(47);wait(lambda: box('float-retoggle')==resized)
    feed(b,'quit'); assert b.wait(4)==0
    fixed=fixture('float-fixed','ff28b478','small');marker('float-fixed','COMMIT root 80x50')
    chord(47); wait(lambda: (r:=box('float-natural')) and dimensions(r)==(80,50))
    feed(fixed,'quit'); assert fixed.wait(4)==0
    feed(a,'quit'); assert a.wait(4)==0
    print('floating:',initial,'->',moved,'->',resized,'; natural 80x50, tile, overlap input, mode/workspace restore PASS',flush=True)
