import React, { useState, useEffect, useCallback, useRef } from 'react';
import axios from 'axios';
import {
  Box, Paper, Table, TableBody, TableCell, TableContainer, TableHead, TableRow,
  TextField, Button, IconButton, Tooltip, Typography, Alert, CircularProgress,
  List, ListItemButton, ListItemText, Chip, Dialog, DialogTitle, DialogContent,
  DialogActions, Select, MenuItem, FormControl, InputLabel, InputAdornment,
  FormControlLabel, Switch, useTheme,
} from '@mui/material';
import CloseIcon from '@mui/icons-material/Close';
import RefreshIcon from '@mui/icons-material/Refresh';
import NotificationsActiveIcon from '@mui/icons-material/NotificationsActive';
import NotificationsOffIcon from '@mui/icons-material/NotificationsOff';
import EditIcon from '@mui/icons-material/Edit';
import { normalizeQuote, formatNumber, currencySymbol } from '../utils/currency';
import type { AlertDirection, Quote, StockSearchResult, WatchlistItem } from '../types';

const API_URL = process.env.REACT_APP_API_URL || 'http://localhost:3001/api';
const REFRESH_MS = 60000;

// Accepts German ("12,50") and English ("12.50") decimal input.
const parseDecimal = (v: string): number | null => {
  const t = v.trim();
  const n = Number(t.includes(',') ? t.replace(/\./g, '').replace(',', '.') : t);
  return Number.isFinite(n) && n > 0 ? n : null;
};

const fmtDateTime = (s?: string | null): string => {
  if (!s) return '';
  // Postgres "YYYY-MM-DD HH:MM:SS(.ffffff)" — server time.
  const [d, t] = s.split(' ');
  return `${d.split('-').reverse().join('.')}${t ? ' ' + t.substring(0, 5) : ''}`;
};

interface AlertDraft {
  item: WatchlistItem;
  price: string;
  direction: AlertDirection;
  directionTouched: boolean;
  active: boolean;
}

const Watchlist: React.FC = () => {
  const muiTheme = useTheme();
  const gainColor = muiTheme.palette.mode === 'dark' ? '#81c784' : '#2e7d32';
  const lossColor = muiTheme.palette.mode === 'dark' ? '#e57373' : '#c62828';

  const [items, setItems] = useState<WatchlistItem[]>([]);
  const [quotes, setQuotes] = useState<Record<string, Quote | null>>({});
  const [quotesUpdatedAt, setQuotesUpdatedAt] = useState<Date | null>(null);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState('');

  // --- add form ---
  const [query, setQuery] = useState('');
  const [results, setResults] = useState<StockSearchResult[]>([]);
  const [searching, setSearching] = useState(false);
  const [selected, setSelected] = useState<StockSearchResult | null>(null);
  const [selectedQuote, setSelectedQuote] = useState<Quote | null>(null);
  const [newAlertPrice, setNewAlertPrice] = useState('');
  const [adding, setAdding] = useState(false);
  const [addError, setAddError] = useState('');
  const debounceRef = useRef<NodeJS.Timeout | null>(null);

  const [draft, setDraft] = useState<AlertDraft | null>(null);
  const [saving, setSaving] = useState(false);
  const [draftError, setDraftError] = useState('');

  const fetchQuote = async (symbol: string): Promise<Quote | null> => {
    try {
      const { data } = await axios.get(`${API_URL}/stocks/quote`, { params: { symbol } });
      const q = data.quote;
      return q && q.price != null ? normalizeQuote(q.price, q.currency) : null;
    } catch { return null; }
  };

  const loadQuotes = useCallback(async (list: WatchlistItem[]) => {
    const tickers = Array.from(new Set(list.map((i) => i.ticker)));
    const fetched = await Promise.all(tickers.map((t) => fetchQuote(t)));
    const map: Record<string, Quote | null> = {};
    tickers.forEach((t, i) => { map[t] = fetched[i]; });
    setQuotes(map);
    setQuotesUpdatedAt(new Date());
  }, []);

  const loadItems = useCallback(async (withQuotes = true) => {
    try {
      const { data } = await axios.get(`${API_URL}/watchlist`);
      const list: WatchlistItem[] = data.items || [];
      setItems(list);
      setError('');
      if (withQuotes && list.length > 0) loadQuotes(list);
    } catch (err: any) {
      setError(err.response?.data?.message || 'Watchlist konnte nicht geladen werden.');
    } finally {
      setLoading(false);
    }
  }, [loadQuotes]);

  useEffect(() => { loadItems(); }, [loadItems]);

  // Periodic refresh: live quotes + alert status (the server fires the alerts).
  useEffect(() => {
    const interval = setInterval(() => loadItems(), REFRESH_MS);
    return () => clearInterval(interval);
  }, [loadItems]);

  // Debounced stock search.
  useEffect(() => {
    if (debounceRef.current) clearTimeout(debounceRef.current);
    if (!query || query.trim().length < 2 || (selected && query === `${selected.symbol} - ${selected.name}`)) {
      setResults([]); setSearching(false);
      return;
    }
    setSearching(true);
    debounceRef.current = setTimeout(async () => {
      try {
        const { data } = await axios.get(`${API_URL}/stocks/search`, { params: { q: query } });
        setResults(data.results || []);
      } catch { setResults([]); }
      finally { setSearching(false); }
    }, 400);
    return () => { if (debounceRef.current) clearTimeout(debounceRef.current); };
  }, [query, selected]);

  const selectStock = async (stock: StockSearchResult) => {
    setSelected(stock);
    setQuery(`${stock.symbol} - ${stock.name}`);
    setResults([]);
    setAddError('');
    setSelectedQuote(null);
    setSelectedQuote(await fetchQuote(stock.symbol));
  };

  const resetAddForm = () => {
    setSelected(null); setSelectedQuote(null); setQuery(''); setNewAlertPrice(''); setAddError('');
  };

  const handleAdd = async (e: React.FormEvent) => {
    e.preventDefault();
    if (!selected) { setAddError('Bitte zuerst eine Aktie suchen und auswählen.'); return; }
    const alertPrice = newAlertPrice.trim() ? parseDecimal(newAlertPrice) : null;
    if (newAlertPrice.trim() && alertPrice == null) { setAddError('Ungültiger Alarmpreis.'); return; }
    if (items.some((i) => i.ticker === selected.symbol)) { setAddError(`${selected.symbol} ist bereits auf der Watchlist.`); return; }
    const direction: AlertDirection =
      alertPrice != null && selectedQuote && alertPrice < selectedQuote.price ? 'below' : 'above';
    setAdding(true);
    try {
      await axios.post(`${API_URL}/watchlist`, {
        ticker: selected.symbol,
        name: selected.name,
        currency: selectedQuote?.currency,
        alert_price: alertPrice ?? undefined,
        alert_direction: direction,
        alert_active: alertPrice != null,
      });
      resetAddForm();
      loadItems();
    } catch (err: any) {
      setAddError(err.response?.data?.message || 'Hinzufügen fehlgeschlagen.');
    } finally {
      setAdding(false);
    }
  };

  const handleDelete = async (item: WatchlistItem) => {
    if (!window.confirm(`${item.ticker} von der Watchlist entfernen?`)) return;
    try { await axios.delete(`${API_URL}/watchlist/${item.id}`); setItems((p) => p.filter((i) => i.id !== item.id)); }
    catch (err: any) { alert(err.response?.data?.message || 'Löschen fehlgeschlagen.'); }
  };

  const saveAlert = async (item: WatchlistItem, price: number | null, direction: AlertDirection, active: boolean) => {
    const { data } = await axios.put(`${API_URL}/watchlist/${item.id}`, {
      alert_price: price ?? undefined,
      alert_direction: direction,
      alert_active: active,
    });
    setItems((prev) => prev.map((i) => (i.id === item.id ? data.item : i)));
  };

  // Bell: arm/disarm. Re-arming a triggered alert also resets it.
  const handleToggle = async (item: WatchlistItem) => {
    if (item.alert_price == null) { openDraft(item); return; }
    const armed = item.alert_active && !item.alert_triggered_at;
    try { await saveAlert(item, item.alert_price, item.alert_direction, !armed); }
    catch (err: any) { alert(err.response?.data?.message || 'Alarm konnte nicht geändert werden.'); }
  };

  const openDraft = (item: WatchlistItem) => {
    setDraftError('');
    setDraft({
      item,
      price: item.alert_price != null ? String(item.alert_price).replace('.', ',') : '',
      direction: item.alert_direction || 'above',
      directionTouched: item.alert_price != null,
      active: true,
    });
  };

  const handleDraftPrice = (value: string) => {
    if (!draft) return;
    const next = { ...draft, price: value };
    // Suggest the direction from the current price until the user picks one.
    const p = parseDecimal(value);
    const current = quotes[draft.item.ticker]?.price;
    if (!draft.directionTouched && p != null && current != null) {
      next.direction = p < current ? 'below' : 'above';
    }
    setDraft(next);
  };

  const handleDraftSave = async () => {
    if (!draft) return;
    const price = draft.price.trim() ? parseDecimal(draft.price) : null;
    if (draft.price.trim() && price == null) { setDraftError('Ungültiger Alarmpreis.'); return; }
    if (draft.active && price == null) { setDraftError('Für einen aktiven Alarm wird ein Preis benötigt.'); return; }
    setSaving(true);
    try {
      await saveAlert(draft.item, price, draft.direction, draft.active && price != null);
      setDraft(null);
    } catch (err: any) {
      setDraftError(err.response?.data?.message || 'Alarm konnte nicht gespeichert werden.');
    } finally {
      setSaving(false);
    }
  };

  const draftCurrency = draft ? (quotes[draft.item.ticker]?.currency || draft.item.currency || 'EUR') : 'EUR';
  const draftCurrent = draft ? quotes[draft.item.ticker]?.price ?? draft.item.last_price ?? null : null;

  return (
    <Box>
      <Paper sx={{ p: 2, mb: 3 }}>
        <Box component="form" onSubmit={handleAdd} display="flex" gap={2} alignItems="flex-start" flexWrap="wrap">
          <Box sx={{ position: 'relative', flex: '1 1 320px' }}>
            <TextField
              fullWidth size="small" label="Aktie suchen (Name oder Ticker)"
              value={query}
              onChange={(e) => { setQuery(e.target.value); if (selected) { setSelected(null); setSelectedQuote(null); } }}
              InputProps={{ endAdornment: searching ? <CircularProgress size={18} /> : undefined }}
              helperText={selected
                ? (selectedQuote ? `Aktueller Kurs: ${formatNumber(selectedQuote.price)} ${currencySymbol(selectedQuote.currency)}` : 'Kurs wird geladen…')
                : ' '}
            />
            {results.length > 0 && (
              <Paper elevation={4} sx={{ position: 'absolute', zIndex: 10, left: 0, right: 0, top: 42, maxHeight: 300, overflow: 'auto' }}>
                <List dense disablePadding>
                  {results.map((r) => (
                    <ListItemButton key={r.symbol} onClick={() => selectStock(r)}>
                      <ListItemText primary={`${r.symbol} – ${r.name}`} secondary={r.exchange} />
                    </ListItemButton>
                  ))}
                </List>
              </Paper>
            )}
          </Box>
          <TextField
            size="small" label="Alarm bei (optional)" sx={{ width: 190 }}
            value={newAlertPrice} onChange={(e) => setNewAlertPrice(e.target.value)}
            InputProps={{ endAdornment: <InputAdornment position="end">{currencySymbol(selectedQuote?.currency || 'EUR')}</InputAdornment> }}
            helperText={(() => {
              const p = parseDecimal(newAlertPrice);
              if (p == null || !selectedQuote) return ' ';
              return p < selectedQuote.price ? 'Alarm wenn Kurs fällt' : 'Alarm wenn Kurs steigt';
            })()}
          />
          <Button type="submit" variant="contained" disabled={adding || !selected} sx={{ mt: '2px' }}>
            {adding ? 'Füge hinzu…' : 'Zur Watchlist'}
          </Button>
        </Box>
        {addError && <Alert severity="error" sx={{ mt: 1 }}>{addError}</Alert>}
      </Paper>

      {loading && <Box display="flex" justifyContent="center" py={6}><CircularProgress /></Box>}
      {!loading && error && <Alert severity="error">{error}</Alert>}
      {!loading && !error && items.length === 0 && (
        <Alert severity="info">Die Watchlist ist leer. Oben eine Aktie suchen und hinzufügen.</Alert>
      )}

      {!loading && !error && items.length > 0 && (
        <>
          <Box display="flex" alignItems="center" gap={2} mb={1}>
            <Button size="small" startIcon={<RefreshIcon />} onClick={() => loadItems()}>Aktualisieren</Button>
            {quotesUpdatedAt && (
              <Typography variant="caption" color="text.secondary">
                Kurse: {quotesUpdatedAt.toLocaleTimeString('de-DE')} · automatisch jede Minute
              </Typography>
            )}
          </Box>
          <TableContainer component={Paper}>
            <Table size="small">
              <TableHead>
                <TableRow>
                  <TableCell>Ticker</TableCell>
                  <TableCell>Name</TableCell>
                  <TableCell align="right">Akt. Kurs</TableCell>
                  <TableCell align="right">Preisalarm</TableCell>
                  <TableCell align="right">Abstand</TableCell>
                  <TableCell>Status</TableCell>
                  <TableCell />
                </TableRow>
              </TableHead>
              <TableBody>
                {items.map((item) => {
                  const quote = quotes[item.ticker] ?? null;
                  const currency = quote?.currency || item.currency || 'EUR';
                  const sym = currencySymbol(currency);
                  const current = quote?.price ?? item.last_price ?? null;
                  const hasAlert = item.alert_price != null;
                  const triggered = !!item.alert_triggered_at;
                  const armed = item.alert_active && !triggered && hasAlert;
                  const below = item.alert_direction === 'below';

                  // Distance the price still has to move to hit the target.
                  const distPct = hasAlert && current != null && current > 0
                    ? ((item.alert_price! - current) / current) * 100
                    : null;

                  let status: React.ReactNode;
                  if (triggered) {
                    status = (
                      <Tooltip title={`Ausgelöst bei ${formatNumber(item.triggered_price)} ${sym} – E-Mail verschickt. Zum erneuten Scharfschalten auf die Glocke klicken.`}>
                        <Chip size="small" color="success" label={`Ausgelöst ${fmtDateTime(item.alert_triggered_at)}`} />
                      </Tooltip>
                    );
                  } else if (armed) {
                    status = <Chip size="small" color="warning" variant="outlined" label="Aktiv" />;
                  } else if (hasAlert) {
                    status = <Chip size="small" variant="outlined" label="Pausiert" />;
                  } else {
                    status = <Typography variant="caption" color="text.disabled">kein Alarm</Typography>;
                  }

                  return (
                    <TableRow key={item.id} hover sx={triggered ? { bgcolor: 'rgba(46,125,50,0.12)' } : undefined}>
                      <TableCell><strong>{item.ticker}</strong></TableCell>
                      <TableCell>{item.name}</TableCell>
                      <TableCell align="right" sx={{ fontWeight: 700 }}>
                        {current != null ? `${formatNumber(current)} ${sym}` : '…'}
                      </TableCell>
                      <TableCell align="right" sx={{ whiteSpace: 'nowrap', cursor: 'pointer' }} onClick={() => openDraft(item)}>
                        {hasAlert ? `${below ? '≤' : '≥'} ${formatNumber(item.alert_price)} ${sym}` : '–'}
                      </TableCell>
                      <TableCell align="right" sx={{ color: distPct == null ? 'inherit' : distPct >= 0 ? gainColor : lossColor }}>
                        {distPct == null || triggered ? '–' : `${distPct >= 0 ? '+' : ''}${distPct.toFixed(2)} %`}
                      </TableCell>
                      <TableCell>{status}</TableCell>
                      <TableCell align="right" sx={{ whiteSpace: 'nowrap' }}>
                        <Tooltip title="Alarm bearbeiten">
                          <IconButton size="small" onClick={() => openDraft(item)}><EditIcon fontSize="small" /></IconButton>
                        </Tooltip>
                        <Tooltip title={!hasAlert ? 'Alarm setzen' : armed ? 'Alarm pausieren' : 'Alarm (wieder) scharf schalten'}>
                          <IconButton size="small" color={armed ? 'warning' : 'default'} onClick={() => handleToggle(item)}>
                            {armed ? <NotificationsActiveIcon fontSize="small" /> : <NotificationsOffIcon fontSize="small" />}
                          </IconButton>
                        </Tooltip>
                        <Tooltip title="Von Watchlist entfernen">
                          <IconButton size="small" color="error" onClick={() => handleDelete(item)}><CloseIcon fontSize="small" /></IconButton>
                        </Tooltip>
                      </TableCell>
                    </TableRow>
                  );
                })}
              </TableBody>
            </Table>
          </TableContainer>
          <Typography variant="caption" color="text.secondary" sx={{ mt: 1, display: 'block' }}>
            Preisalarme werden vom Server laufend geprüft – auch wenn die App geschlossen ist – und lösen einmalig eine E-Mail aus.
            Preise in der Handelswährung der Aktie.
          </Typography>
        </>
      )}

      <Dialog open={!!draft} onClose={() => setDraft(null)} maxWidth="xs" fullWidth>
        {draft && (
          <>
            <DialogTitle>Preisalarm – {draft.item.ticker}</DialogTitle>
            <DialogContent>
              <Typography variant="body2" color="text.secondary" mb={2}>
                {draft.item.name}
                {draftCurrent != null && <> · aktuell {formatNumber(draftCurrent)} {currencySymbol(draftCurrency)}</>}
              </Typography>
              <Box display="flex" flexDirection="column" gap={2}>
                <FormControl size="small" fullWidth>
                  <InputLabel>Auslösen wenn Kurs</InputLabel>
                  <Select
                    label="Auslösen wenn Kurs"
                    value={draft.direction}
                    onChange={(e) => setDraft({ ...draft, direction: e.target.value as AlertDirection, directionTouched: true })}
                  >
                    <MenuItem value="above">steigt auf oder über</MenuItem>
                    <MenuItem value="below">fällt auf oder unter</MenuItem>
                  </Select>
                </FormControl>
                <TextField
                  size="small" label="Preis" autoFocus fullWidth
                  value={draft.price}
                  onChange={(e) => handleDraftPrice(e.target.value)}
                  onKeyDown={(e) => { if (e.key === 'Enter') handleDraftSave(); }}
                  InputProps={{ endAdornment: <InputAdornment position="end">{currencySymbol(draftCurrency)}</InputAdornment> }}
                />
                <FormControlLabel
                  control={<Switch checked={draft.active} onChange={(e) => setDraft({ ...draft, active: e.target.checked })} />}
                  label="Alarm aktiv"
                />
                {(() => {
                  const p = parseDecimal(draft.price);
                  if (p == null || draftCurrent == null) return null;
                  const wouldFireNow = draft.direction === 'above' ? draftCurrent >= p : draftCurrent <= p;
                  return wouldFireNow
                    ? <Alert severity="warning">Der aktuelle Kurs erfüllt diese Bedingung bereits – der Alarm löst bei der nächsten Prüfung sofort aus.</Alert>
                    : null;
                })()}
                {draft.item.alert_triggered_at && (
                  <Alert severity="info">Speichern setzt den ausgelösten Alarm zurück.</Alert>
                )}
                {draftError && <Alert severity="error">{draftError}</Alert>}
              </Box>
            </DialogContent>
            <DialogActions>
              <Button onClick={() => setDraft(null)}>Abbrechen</Button>
              <Button variant="contained" onClick={handleDraftSave} disabled={saving}>Speichern</Button>
            </DialogActions>
          </>
        )}
      </Dialog>
    </Box>
  );
};

export default Watchlist;
