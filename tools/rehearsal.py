"""Shared setup and replay checks for disposable CLI rehearsals only."""
import json
import subprocess


class Rehearsal:
    def __init__(self,game,save,actor):
        self.game=game
        self.actor=actor
        self.save=save

    def run(self,cmd,*args,doc=None,fail=False):
        before = self.save.read_bytes() if fail else None
        p = subprocess.run([self.game,cmd,self.save,*args], input=json.dumps(doc) if doc else None,
                           capture_output=True,text=True,timeout=15)
        if fail:
            assert p.returncode and self.save.read_bytes()==before, (args,p.stderr)
        else:
            assert p.returncode==0, (cmd,args,p.stderr)
        return p.stdout

    def dm(self,*args,doc=None):
        return json.loads(self.run("dm",*args,doc=doc))

    def act(self,key,action,*args):
        request=("act",key,self.actor,action,*args)
        result=self.dm(*request)
        assert result==self.dm("receipt",key)==self.dm(*request)
        return result

    def state(self):
        current=self.dm("checkpoint")
        assert current==self.dm("resume")
        return current

    def prepare_world(self,source,scenes,sheet,opening=None,*,profile=None,gear=()):
        if self.save.exists() or self.save.is_symlink():
            raise FileExistsError(self.save)
        world=json.loads(source.read_text())
        self.run("init",source)
        for path in scenes:
            draft=json.loads(path.read_text())
            self.run("scene-prepare",path)
            assert json.loads(self.run("scene-draft",draft["scene_id"]))==draft
        self.run("actor-add",self.actor,*sheet)
        self.act("begin","start",*([profile] if profile else []))
        for i,(action,item) in enumerate(gear):
            self.act(f"opening-gear-{i}",action,item)
        for person in world.get("npcs",[]):
            if "profile" in person:
                self.run("npc-add",person["ref"],person["name"],person["location"],person["profile"])
        if opening:
            self.dm("remember","opening","-",doc=opening)
        return self.state()
