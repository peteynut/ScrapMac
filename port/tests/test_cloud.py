"""Run against fake worlds and a temporary simulated Steam directory."""
from pathlib import Path
import sqlite3
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
import cloud

class Cloud(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        root=Path(self.tmp.name).resolve()
        self.steam=root/'Steam'
        self.profile=root/'private'
        self.base=self.profile/'saves'/cloud.REL/'User_123'
        self.original=self.steam/'steamapps/compatdata/387990/pfx/drive_c/users/steamuser'/cloud.USER_BASE/'User_123/Save'
        self.original.mkdir(parents=True)
        (self.base/'Save').mkdir(parents=True)
        (self.base/'Save/untouched').write_text('private')
        (self.base/'settings.json').write_text('{}')
        self.world=self.original/'test.db'
        db=sqlite3.connect(self.world)
        db.execute('create table objects (id integer)')
        db.commit()
        db.close()
        self.sha=cloud.checksum(self.world)
        self.index=self.steam/'userdata/123/387990/remotecache.vdf'
        self.index.parent.mkdir(parents=True)
        self.index.write_text('"Axolot Games/Scrap Mechanic/User/User_123/Save/test.db"\n{\n"sha" "'+self.sha+'"\n}')
    def test_backup_and_mapping(self):
        saves=cloud.prepare_cloud(self.profile,self.steam)
        folder=saves/cloud.REL/'User_123'
        self.assertTrue((folder/'Save').samefile(self.original))
        self.assertFalse((folder/'settings.json').is_symlink())
        self.assertEqual((self.base/'Save/untouched').read_text(),'private')
        self.assertEqual(cloud.checksum(self.world),self.sha)
        backup=next((self.profile/'cloud-backups').glob('*/test.db'))
        self.assertFalse(backup.samefile(self.world))
        self.assertEqual(cloud.checksum(backup),self.sha)
    def test_stale_cache_stops_before_link(self):
        self.index.write_text(self.index.read_text().replace(self.sha,'0'*40))
        with self.assertRaises(ValueError): cloud.prepare_cloud(self.profile,self.steam)
        self.assertFalse((self.profile/'cloud-profile').exists())
    def test_in_use(self):
        self.world.with_suffix('.db-wal').touch()
        with self.assertRaises(ValueError): cloud.prepare_cloud(self.profile,self.steam)
    def test_link_in_save_folder(self):
        (self.original/'unsafe').symlink_to(self.tmp.name)
        with self.assertRaises(ValueError): cloud.prepare_cloud(self.profile,self.steam)
    def test_no_surprise_redirect(self):
        (self.profile/'cloud-profile').symlink_to(self.steam)
        with self.assertRaises(ValueError): cloud.prepare_cloud(self.profile,self.steam)
if __name__=='__main__':unittest.main()
